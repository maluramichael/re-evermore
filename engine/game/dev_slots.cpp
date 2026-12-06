#include "game/dev_slots.h"

#include <cstdio>
#include <ctime>
#include <utility>

#include "core/log.h"

namespace evermore::game {
namespace {

constexpr int kSecondsPerMinute = 60;
constexpr int kSecondsPerHour = 3600;

std::string fmt(const char* f, auto... args) {
    char buf[96];
    std::snprintf(buf, sizeof buf, f, args...);
    return buf;
}

std::size_t slot_index(int slot) {
    return static_cast<std::size_t>(slot < 1 ? 0 : (slot > debug::kDevSlots ? debug::kDevSlots - 1 : slot - 1));
}

std::string where(const SlotRecord& r) {
    if (r.memory && r.file) return "MEMORY + FILE";
    if (r.memory) return "MEMORY ONLY";
    return "FILE (LOAD REPLAYS)";
}

}  // namespace

DevSlots::DevSlots(std::filesystem::path dir, std::string start) : dir_(std::move(dir)), start_(std::move(start)) {
    if (dir_.empty()) return;
    for (int slot = 1; slot <= debug::kDevSlots; ++slot) scan(slot);
}

void DevSlots::scan(int slot) {
    DevState head;
    SlotRecord& r = rec(slot);
    if (!load_devstate_header(devstate_file(dir_, slot), head)) return;
    r.file = true;
    r.start = head.start;
    r.meta = head.meta;
    r.ticks = head.ticks;
    if (!load_bmp(devstate_preview_file(dir_, slot).wstring(), r.preview)) r.preview = Image();
}

SlotRecord& DevSlots::rec(int slot) {
    return slots_[slot_index(slot)];
}

const SlotRecord& DevSlots::at(int slot) const {
    return slots_[slot_index(slot)];
}

bool DevSlots::loadable(int slot) const {
    const SlotRecord& r = at(slot);
    return r.memory.has_value() || (r.file && r.start == start_);
}

bool DevSlots::save(int slot, Snapshot snap, const DevStateMeta& meta, Image preview) {
    SlotRecord& r = rec(slot);
    r.start = start_;
    r.meta = meta;
    r.ticks = snap.inputs.size();
    r.preview = std::move(preview);
    bool ok = true;
    if (!dir_.empty()) {
        DevState s;
        s.start = start_;
        s.meta = meta;
        s.inputs = snap.inputs;
        const auto file = devstate_file(dir_, slot);
        ok = save_devstate(file, s);
        // Ohne Datei kein Vorschaubild daneben, und ohne Bild keins von früher: es gehörte zu einem anderen Stand.
        const auto bmp = devstate_preview_file(dir_, slot);
        std::error_code ec;
        std::filesystem::remove(bmp, ec);
        if (ok && r.preview.width > 0 && !save_bmp(r.preview, bmp.wstring()))
            log_line("Platz " + std::to_string(slot) + ": Vorschaubild nicht schreibbar");
        if (!ok) log_line("Platz " + std::to_string(slot) + ": " + file.string() + " nicht schreibbar");
        r.file = ok;
    }
    r.memory = std::move(snap);
    return ok;
}

bool DevSlots::remove(int slot) {
    SlotRecord& r = rec(slot);
    const bool was = r.used();
    if (!dir_.empty() && !remove_devstate(dir_, slot))
        log_line("Platz " + std::to_string(slot) + ": Datei nicht löschbar");
    r = SlotRecord();
    return was;
}

SlotFile DevSlots::read_inputs(int slot, std::vector<std::uint16_t>& inputs) const {
    if (dir_.empty()) return SlotFile::Missing;
    const auto file = devstate_file(dir_, slot);
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return SlotFile::Missing;
    DevState s;
    if (!load_devstate(file, s)) return SlotFile::Broken;
    if (s.start != start_) return SlotFile::OtherStart;
    inputs = std::move(s.inputs);
    return SlotFile::Ok;
}

void DevSlots::keep(int slot, Snapshot snap) {
    rec(slot).memory = std::move(snap);
}

std::string local_time_text() {
    const std::time_t now = std::time(nullptr);
    std::tm t{};
    if (localtime_s(&t, &now) != 0) return "?";
    return fmt("%04d-%02d-%02d %02d:%02d:%02d", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min,
               t.tm_sec);
}

std::string play_time_text(std::size_t ticks, int logic_hz) {
    if (logic_hz <= 0) return "?";
    const std::size_t s = ticks / static_cast<std::size_t>(logic_hz);
    if (s >= kSecondsPerHour)
        return fmt("%zu:%02zu:%02zu", s / kSecondsPerHour, s / kSecondsPerMinute % kSecondsPerMinute,
                   s % kSecondsPerMinute);
    return fmt("%zu:%02zu", s / kSecondsPerMinute, s % kSecondsPerMinute);
}

std::string slot_label(int slot, const SlotRecord& r) {
    std::string name = !r.used() ? "EMPTY" : (r.meta.scene.empty() ? "SAVED" : r.meta.scene);
    std::string label = std::to_string(slot) + " " + name;
    if (label.size() > kSlotLabelChars) label.resize(kSlotLabelChars);
    return label;
}

std::vector<std::string> slot_details(const SlotRecord& r, const std::string& current_start) {
    if (!r.used()) return {"EMPTY", "F5 OR S SAVES HERE"};
    const DevStateMeta& m = r.meta;
    std::vector<std::string> d;
    d.push_back((m.scene.empty() ? std::string("?") : m.scene) + (m.map >= 0 ? fmt("  MAP %d", m.map) : "  MAP -") +
                (m.frame >= 0 ? fmt("  FRAME %d", m.frame) : "  FRAME ?"));
    d.push_back("TIME " + play_time_text(r.ticks, m.logic_hz) + fmt(" (%zu / %d HZ)", r.ticks, m.logic_hz));
    d.push_back("SAVED " + (m.saved.empty() ? std::string("?") : m.saved));
    d.push_back(where(r));
    if (r.start != current_start) d.push_back("OTHER START: " + r.start);
    return d;
}

}  // namespace evermore::game

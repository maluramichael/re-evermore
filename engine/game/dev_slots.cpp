#include "game/dev_slots.h"

#include <ctime>
#include <utility>
#include "core/format.h"

#include "core/log_line.h"
#include "core/utf8.h"

namespace evermore::game {
namespace {

constexpr int kSecondsPerMinute = 60;
constexpr int kSecondsPerHour = 3600;

std::size_t slot_index(int slot) {
    return static_cast<std::size_t>(slot < 1 ? 0 : (slot > debug::kDevSlots ? debug::kDevSlots - 1 : slot - 1));
}

std::string where(const SlotRecord& r) {
    if (r.memory && r.file) return "MEMORY + FILE";
    if (r.memory) return "MEMORY ONLY";
    return "FILE (LOAD REPLAYS)";
}

void log_slot(int slot, const std::string& text) {
    log_line("Platz " + std::to_string(slot) + ": " + text);
}

}  // namespace

DevSlots::DevSlots(std::filesystem::path dir, std::string start, std::string rom)
    : dir_(std::move(dir)), start_(std::move(start)), rom_(std::move(rom)) {
    if (dir_.empty()) return;
    for (int slot = 1; slot <= debug::kDevSlots; ++slot) scan(slot);
}

void DevSlots::scan(int slot) {
    DevState head;
    SlotRecord& r = rec(slot);
    if (!load_devstate_header(devstate_file(dir_, slot), head)) return;
    r.file = true;
    r.start = head.start;
    r.rom = head.rom;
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
    return r.memory.has_value() || (r.file && r.start == start_ && r.rom == rom_);
}

SlotSave DevSlots::save(int slot, Snapshot snap, const DevStateMeta& meta, Image preview) {
    // Was sich nicht wieder laden ließe, wird gar nicht gesichert (der Platz bleibt, wie er war).
    if (snap.inputs.size() > kMaxDevStateInputs) return SlotSave::TooLong;
    SlotRecord& r = rec(slot);
    r.start = start_;
    r.rom = rom_;
    r.meta = meta;
    r.ticks = snap.inputs.size();
    r.preview = std::move(preview);
    bool ok = true;
    if (!dir_.empty() && !snap.teleported) {  // a jumped run cannot be replayed
        DevState s;
        s.start = start_;
        s.rom = rom_;
        s.meta = meta;
        s.inputs = snap.inputs;
        const auto file = devstate_file(dir_, slot);
        ok = save_devstate(file, s);
        if (!ok) log_slot(slot, narrow(file.wstring()) + " nicht schreibbar");
        // Das Vorschaubild erst ersetzen, wenn die Platzdatei steht; ein altes Bild ohne neues gehörte zu einem
        // anderen Stand und fällt weg.
        if (ok) {
            const auto bmp = devstate_preview_file(dir_, slot);
            std::error_code ec;
            std::filesystem::remove(bmp, ec);
            if (r.preview.width > 0 && !save_bmp(r.preview, bmp.wstring()))
                log_slot(slot, narrow(bmp.wstring()) + " nicht schreibbar");
        }
        r.file = ok;
    }
    r.memory = std::move(snap);
    return ok ? SlotSave::Saved : SlotSave::NoFile;
}

SlotErase DevSlots::remove(int slot) {
    SlotRecord& r = rec(slot);
    if (!r.used()) return SlotErase::Empty;
    if (!dir_.empty() && !remove_devstate(dir_, slot)) {
        // Die Datei steht noch (z. B. von einem anderen Programm geöffnet): der Platz gilt weiter als belegt.
        log_slot(slot, "Datei nicht löschbar");
        return SlotErase::Failed;
    }
    r = SlotRecord();
    return SlotErase::Erased;
}

SlotFile open_devstate(const std::filesystem::path& file, const std::string& rom, const std::string& start,
                       DevStateReader& reader) {
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) return SlotFile::Missing;
    if (!reader.open(file)) return SlotFile::Broken;
    if (reader.state().rom != rom) return SlotFile::OtherRom;
    if (reader.state().start != start) return SlotFile::OtherStart;
    return SlotFile::Ok;
}

SlotFile DevSlots::open_file(int slot, DevStateReader& reader) const {
    if (dir_.empty()) return SlotFile::Missing;
    return open_devstate(devstate_file(dir_, slot), rom_, start_, reader);
}

SlotFile DevSlots::read_inputs(int slot, std::vector<std::uint16_t>& inputs) const {
    DevStateReader reader;
    const SlotFile f = open_file(slot, reader);
    if (f != SlotFile::Ok) return f;
    if (reader.advance(nullptr) != DevStateReader::Status::Done) return SlotFile::Broken;
    inputs = reader.take().inputs;
    return SlotFile::Ok;
}

void DevSlots::keep(int slot, Snapshot snap) {
    rec(slot).memory = std::move(snap);
}

std::string local_time_text() {
    const std::time_t now = std::time(nullptr);
    std::tm t{};
#ifdef _WIN32
    if (localtime_s(&t, &now) != 0) return "?";
#else
    if (localtime_r(&now, &t) == nullptr) return "?";
#endif
    return evermore::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour,
                            t.tm_min, t.tm_sec);
}

std::string play_time_text(std::size_t ticks, int logic_hz) {
    if (logic_hz <= 0) return "?";
    const std::size_t s = ticks / static_cast<std::size_t>(logic_hz);
    if (s >= kSecondsPerHour)
        return evermore::format("{}:{:02}:{:02}", s / kSecondsPerHour, s / kSecondsPerMinute % kSecondsPerMinute,
                                s % kSecondsPerMinute);
    return evermore::format("{}:{:02}", s / kSecondsPerMinute, s % kSecondsPerMinute);
}

std::string slot_label(int slot, const SlotRecord& r) {
    std::string name = !r.used() ? "EMPTY" : (r.meta.scene.empty() ? "SAVED" : r.meta.scene);
    std::string label = std::to_string(slot) + " " + name;
    if (label.size() > kSlotLabelChars) label.resize(kSlotLabelChars);
    return label;
}

std::vector<std::string> slot_details(const SlotRecord& r, const std::string& start, const std::string& rom) {
    if (!r.used()) return {"EMPTY", "F5 OR S SAVES HERE"};
    const DevStateMeta& m = r.meta;
    std::vector<std::string> d;
    d.push_back((m.scene.empty() ? std::string("?") : m.scene) +
                (m.map >= 0 ? evermore::format("  MAP {}", m.map) : "  MAP -") +
                (m.frame >= 0 ? evermore::format("  FRAME {}", m.frame) : "  FRAME ?"));
    d.push_back("TIME " + play_time_text(r.ticks, m.logic_hz) + evermore::format(" ({} / {} HZ)", r.ticks, m.logic_hz));
    d.push_back("SAVED " + (m.saved.empty() ? std::string("?") : m.saved));
    d.push_back(where(r));
    // Höchstens eine Zeile dazu (das Menü zeigt fünf): die ROM zählt vor dem Start.
    if (r.rom != rom)
        d.push_back("OTHER ROM: " + r.rom.substr(0, 8));
    else if (r.start != start)
        d.push_back("OTHER START: " + r.start);
    return d;
}

}  // namespace evermore::game

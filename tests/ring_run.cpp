#include "ring_run.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "core/bytes.h"
#include "core/strings.h"
#include "re/filesystem.h"
#include "support.h"

namespace evermore {
namespace test {
namespace {

// CMB_DUMP der Läufe (ring_probe.py DUMP): je Bild 4 Byte Bildnummer und diese Bereiche.
struct DumpRange {
    std::uint16_t low, high;
};
constexpr DumpRange kRanges[] = {
    {0x0000, 0x00FF}, {0x0100, 0x01FF}, {0x0340, 0x04FF}, {0x05A0, 0x063F}, {0x06A3, 0x07A2}, {0x07A4, 0x085F},
    {0x0A00, 0x0AFF}, {0x0B00, 0x0B9F}, {0x0BF0, 0x0CBF}, {0x0DD0, 0x0DFF}, {0x0F40, 0x0FAF}, {0x127A, 0x128F},
    {0x1430, 0x143F}, {0x22D0, 0x2370}, {0x3DD0, 0x4020}, {0x4E89, 0x5030}, {0x6187, 0x6388}, {0xAC42, 0xAE61}};
constexpr std::uint16_t kRingOwnerWord = 0x143C;
constexpr std::size_t kWramBytes = 0x20000;

std::size_t record_size() {
    std::size_t n = 4;
    for (const auto& kv : kRanges) {
        const auto& low = kv.low;
        const auto& high = kv.high;
        n += high - low + 1u;
    }
    return n;
}

// Wert hinter "key=" in der Zeile, -1 ohne.
long field(const std::string& line, const char* key, int base = 10) {
    const std::size_t at = line.find(key);
    return at == std::string::npos ? -1 : std::strtol(line.c_str() + at + std::string(key).size(), nullptr, base);
}

re::fs::path first_state(const re::fs::path& dir) {
    std::error_code ec;
    re::fs::path best;
    for (const auto& entry : re::fs::directory_iterator(dir, ec)) {
        const std::string name = entry.path().filename().string();
        if (starts_with(name, "state_") && ends_with(name, "_wram.bin") && (best.empty() || entry.path() < best))
            best = entry.path();
    }
    return best;
}

}  // namespace

bool RingRun::load(const re::fs::path& dir) {
    std::vector<std::uint8_t> data;
    if (!read_file(dir / "frames.bin", data) || !read_file(first_state(dir), wram_) || wram_.size() < kWramBytes)
        return false;
    const std::size_t size = record_size();
    for (std::size_t at = 0; at + size <= data.size(); at += size)
        frames_[static_cast<int>(peek_u32(data, at))].assign(data.begin() + static_cast<std::ptrdiff_t>(at + 4),
                                                             data.begin() + static_cast<std::ptrdiff_t>(at + size));
    read_log(dir / "ring.txt");
    return !frames_.empty() && !passes_.empty();
}

const std::vector<std::uint8_t>& RingRun::wram(int frame) {
    if (frame == wram_frame_) return wram_;
    const auto it = frames_.find(frame);
    if (it == frames_.end()) return wram_;
    std::size_t from = 0;
    for (const auto& kv : kRanges) {
        const auto& low = kv.low;
        const auto& high = kv.high;
        const std::size_t n = high - low + 1u;
        std::copy_n(it->second.begin() + static_cast<std::ptrdiff_t>(from), n, wram_.begin() + low);
        from += n;
    }
    wram_frame_ = frame;
    return wram_;
}

std::uint16_t RingRun::word(int frame, std::uint16_t address) {
    return peek_u16(wram(frame), address);
}

const RingPass* RingRun::pass(int frame) const {
    const auto it = passes_.find(frame);
    return it == passes_.end() ? nullptr : &it->second;
}

void RingRun::log_line(const std::string& line, RingPass& pending) {
    std::istringstream in(line);
    int frame = 0;
    std::string tag, first;
    in >> frame >> tag >> first;
    const auto point = [&] {
        return menu::RingPoint{wrap16(static_cast<int>(field(line, " x="))),
                               wrap16(static_cast<int>(field(line, " y=")))};
    };
    const bool icon = tag == "draw" && first == "from=8EB4E3";
    const bool cursor = tag == "meta" && first == "from=8EB555";
    if ((icon || cursor) && pending.frame == 0) pending.frame = frame;
    if (icon) {
        pending.icons[static_cast<int>((field(line, "blk=", 16) - 0x06A3) / 16)] = point();
        ++icon_draws;
    } else if (cursor) {
        pending.cursor = point();
        ++cursor_draws;
    } else if (tag == "meta" && first == "from=8FC615") {
        // Ohne Zeichnung zählt der Durchgang nur, solange der Ring offen ist (alles ausgeblendet, Zielwahl).
        if (pending.frame == 0 && has_frame(frame) && word(frame, kRingOwnerWord) != 0) pending.frame = frame;
        if (pending.frame != 0) {
            passes_[pending.frame] = pending;
            steps_.insert(pending.frame);
        }
        pending = {};
    } else if (tag == "sound" && starts_with(first, "from=8E")) {
        sounds.emplace_back(frame, static_cast<int>(field(line, " a=", 16)));
    } else if (tag == "text" && first == "y=034D" && line.find("from=8EA") != std::string::npos) {
        const std::size_t open = line.find('"'), close = line.rfind('"');
        if (open != std::string::npos && close > open)
            texts.push_back({frame, line.substr(open + 1, close - open - 1)});
    } else if (tag == "at") {
        if (first == "8EA0B3") opens_.insert(frame);
        // Schließen ($90D043) und die Einstiege der Seiten und der Zielwahl
        for (const char* leave : {"90D043", "8E92AE", "8E9325", "8E939C", "8E9450", "8E94C2", "8E9534", "8E917A"})
            if (first == leave) steps_.insert(frame);
    }
}

void RingRun::read_log(const re::fs::path& path) {
    std::ifstream in(path);
    std::string line;
    RingPass pending;
    while (std::getline(in, line)) log_line(line, pending);
}

re::fs::path ring_runs_dir(const std::string& rom_dir) {
    auto dir = dump_dir(rom_dir, "EVERMORE_RING_RUNS", "ring");
    std::error_code ec;
    if (re::fs::exists(dir, ec)) return dir;
    // <projekte>/re-evermore/.local/roms -> <projekte>/secret-of-evermore-re/assets/dumps/ring
    const auto repos = re::fs::absolute(rom_dir, ec).parent_path().parent_path().parent_path();
    return repos / "secret-of-evermore-re" / "assets" / "dumps" / "ring";
}

}  // namespace test
}  // namespace evermore

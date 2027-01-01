#include "ring_run.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include "core/bytes.h"
#include "core/strings.h"
#include "support.h"

namespace evermore::test {
namespace {

// CMB_DUMP of the runs (ring_probe.py DUMP): per frame 4 bytes of frame number and these ranges.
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
    for (const auto& [low, high] : kRanges) n += high - low + 1u;
    return n;
}

// Value behind "key=" in the line, -1 without.
long field(const std::string& line, const char* key, int base = 10) {
    const std::size_t at = line.find(key);
    return at == std::string::npos ? -1 : std::strtol(line.c_str() + at + std::string(key).size(), nullptr, base);
}

std::filesystem::path first_state(const std::filesystem::path& dir) {
    std::error_code ec;
    std::filesystem::path best;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        const std::string name = entry.path().filename().string();
        if (starts_with(name, "state_") && ends_with(name, "_wram.bin") && (best.empty() || entry.path() < best))
            best = entry.path();
    }
    return best;
}

}  // namespace

bool RingRun::load(const std::filesystem::path& dir) {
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
    for (const auto& [low, high] : kRanges) {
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
        // Without a drawing the pass counts only while the ring is open (everything faded out, target choice).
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
        // Closing ($90D043) and the entry points of the pages and of the target choice
        for (const char* leave : {"90D043", "8E92AE", "8E9325", "8E939C", "8E9450", "8E94C2", "8E9534", "8E917A"})
            if (first == leave) steps_.insert(frame);
    }
}

void RingRun::read_log(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::string line;
    RingPass pending;
    while (evermore::test::read_line(in, line)) log_line(line, pending);
}

std::filesystem::path ring_runs_dir(const std::string& rom_dir) {
    auto dir = dump_dir(rom_dir, "EVERMORE_RING_RUNS", "ring");
    std::error_code ec;
    if (std::filesystem::exists(dir, ec)) return dir;
    // <projects>/re-evermore/.local/roms -> <projects>/secret-of-evermore-re/assets/dumps/ring
    const auto repos = std::filesystem::absolute(rom_dir, ec).parent_path().parent_path().parent_path();
    return repos / "secret-of-evermore-re" / "assets" / "dumps" / "ring";
}

}  // namespace evermore::test

#pragma once
// frames.bin of a fight recording (secret-of-evermore-re tools/field/combat_probe.py): per frame the WRAM at the end in
// the ranges of CMB_DUMP, and the test seam of the path search from it (docs/architecture.md, point 6).
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "core/span.h"

#include "core/bytes.h"
#include "script/memory.h"
#include "support.h"

namespace evermore::test {

class FightFrames {
public:
    using Range = std::array<std::size_t, 2>;  // first and last WRAM address

    // extra: ranges the run recorded in CMB_DUMP behind the shared ones.
    bool load(const std::filesystem::path& path, evermore::span<const Range> extra = {}) {
        std::vector<std::uint8_t> data;
        if (!read_file(path, data)) return false;
        std::vector<Range> ranges(kRanges.begin(), kRanges.end());
        ranges.insert(ranges.end(), extra.begin(), extra.end());
        std::size_t body = 0;
        for (const Range& r : ranges) body += r[1] - r[0] + 1;
        for (std::size_t at = 0; at + 4 + body <= data.size(); at += 4 + body) {
            std::vector<std::uint8_t> wram(script::kWramSize, 0);
            std::size_t from = at + 4;
            for (const Range& r : ranges) {
                std::copy_n(data.begin() + static_cast<std::ptrdiff_t>(from), r[1] - r[0] + 1,
                            wram.begin() + static_cast<std::ptrdiff_t>(r[0]));
                from += r[1] - r[0] + 1;
            }
            frames_[static_cast<int>(peek_u32(data, at))] = std::move(wram);
        }
        return !frames_.empty();
    }
    // A frame as an image with the recorded ranges, the rest 0; nullptr if it is missing.
    const std::vector<std::uint8_t>* at(int frame) const {
        const auto it = frames_.find(frame);
        return it == frames_.end() ? nullptr : &it->second;
    }

private:
    static constexpr std::array<Range, 8> kRanges = {{{0x0000, 0x01FF},
                                                      {0x0A00, 0x0BFF},
                                                      {0x0E00, 0x0FFF},
                                                      {0x2200, 0x29FF},
                                                      {0x3364, 0x3DE4},
                                                      {0x3DE5, 0x4E88},
                                                      {0x4E89, 0x50A6},
                                                      {0x6387, 0x66FF}}};
    std::map<int, std::vector<std::uint8_t>> frames_;
};

// The idle loop $8F97C8 in a frame of the original (search.txt: tools/oracle/search_count.py and
// death_watch.lua): its rounds and the block and phase it starts with in it ($3BC3, $3BC5).
struct IdleSearch {
    int rounds = 0;
    std::uint16_t block = 0, phase = 0;
};
inline constexpr std::uint16_t kWramSearchBlock = 0x3BC3, kWramSearchPhase = 0x3BC5;

// Frame -> idle loop, empty without a file. Lines "frame rounds block phase", block and phase hexadecimal.
inline std::map<int, IdleSearch> load_idle_search(const std::filesystem::path& path) {
    std::map<int, IdleSearch> out;
    std::ifstream in(path);
    for (std::string line; evermore::test::read_line(in, line);) {
        std::istringstream fields(line);
        int frame = 0;
        IdleSearch s;
        if (fields >> frame >> s.rounds >> std::hex >> s.block >> s.phase) out[frame] = s;
    }
    return out;
}

// One step of the path search per pass, as the game does it without a seam: six control blocks in eight phases.
inline constexpr int kSearchRound = 48;

// Does the path search go on after done steps? Until its pointer ($3BC3/$3BC5) and the random value stand as in want,
// the end of the frame. If the random value does not hit in two rounds, the pointer is enough.
inline bool search_on(const std::vector<std::uint8_t>& want, evermore::span<const std::uint8_t> wram, int done) {
    constexpr std::size_t kSearchBlock = 0x3BC3, kSearchPhase = 0x3BC5, kRngBytes = 8;
    const bool cursor = peek_u16(wram, kSearchBlock) == peek_u16(want, kSearchBlock) &&
                        peek_u16(wram, kSearchPhase) == peek_u16(want, kSearchPhase);
    const bool dice =
        std::equal(want.begin() + script::kRng, want.begin() + script::kRng + kRngBytes, wram.begin() + script::kRng);
    if (cursor && (dice || done >= 2 * kSearchRound)) return false;
    return done < 3 * kSearchRound;
}

}  // namespace evermore::test

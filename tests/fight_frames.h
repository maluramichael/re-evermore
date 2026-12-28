#pragma once
// frames.bin eines Kampf-Mitschnitts (secret-of-evermore-re tools/field/combat_probe.py): je Bild das WRAM am Ende in
// den Bereichen von CMB_DUMP, und die Prüfnaht der Wegsuche daraus (docs/architecture.md, Punkt 6).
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
    using Range = std::array<std::size_t, 2>;  // erste und letzte WRAM-Adresse

    // extra: Bereiche, die der Lauf in CMB_DUMP hinter den gemeinsamen aufgezeichnet hat.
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
    // Ein Bild als Abbild mit den aufgezeichneten Bereichen, der Rest 0; nullptr, wenn es fehlt.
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

// Die Leerlaufschleife $8F97C8 in einem Bild des Originals (search.txt: tools/oracle/search_count.py und
// death_watch.lua): ihre Runden und der Block und die Phase, mit denen sie darin beginnt ($3BC3, $3BC5).
struct IdleSearch {
    int rounds = 0;
    std::uint16_t block = 0, phase = 0;
};
inline constexpr std::uint16_t kWramSearchBlock = 0x3BC3, kWramSearchPhase = 0x3BC5;

// Bild -> Leerlaufschleife, leer ohne Datei. Zeilen "Bild Runden Block Phase", Block und Phase hexadezimal.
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

// Ein Schritt der Wegsuche je Durchlauf, wie das Spiel ihn ohne Naht macht: sechs Steuerblöcke in acht Phasen.
inline constexpr int kSearchRound = 48;

// Macht die Wegsuche nach done Schritten weiter? Bis ihr Zeiger ($3BC3/$3BC5) und der Zufall stehen wie in want, dem
// Ende des Bildes. Trifft der Zufall in zwei Runden nicht, genügt der Zeiger.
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

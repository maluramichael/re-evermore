#include "e2e_jungle.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <sstream>

#include "script/memory.h"

namespace evermore::test {

namespace {
constexpr std::size_t kChain = 0x3DDF, kNext = 0x5E;
constexpr int kMaxFigures = 40;
// Züge in rng.txt, mit denen die Figuren eines Durchlaufs beginnen: Zeitgeber ($8FDBE3), Schnüffelpunkt ($8FDCCF).
constexpr std::string_view kFirstDraws[] = {"8FDBE3", "8FDCCF"};
}  // namespace

bool JungleCheck::load(const std::filesystem::path& passes) {
    std::ifstream in(passes);
    for (std::string line; std::getline(in, line);) {
        if (line.find(" m=0038 ") == std::string::npos && line.find(" m=005C ") == std::string::npos) continue;
        const std::size_t at = line.find(" ent=");
        if (at == std::string::npos) continue;
        std::istringstream head(line);
        int frame = 0;
        std::uint32_t tick = 0;
        head >> frame >> std::hex >> tick;
        want_[tick] = line.substr(at + 5);
    }
    return loaded();
}

void JungleCheck::load_rng(const std::filesystem::path& rng) {
    std::ifstream in(rng);
    // Zeilen "Bild PC c=Übertrag w0 w1 w2 w3 s=...": die Wörter beim Aufruf, $0133 zuerst.
    for (std::string line; std::getline(in, line);) {
        std::istringstream fields(line);
        int frame = 0;
        std::string pc, carry;
        std::uint64_t words = 0, word = 0;
        fields >> frame >> pc >> carry >> std::hex;
        for (int i = 0; i < 4; ++i) {
            fields >> word;
            words = words << 16 | (word & 0xFFFF);
        }
        if (fields && std::ranges::find(kFirstDraws, pc) != std::end(kFirstDraws)) rng_.emplace(frame, words);
    }
}

std::optional<std::uint64_t> JungleCheck::rng_before(int from, int to) const {
    // Die Figuren eines Durchlaufs laufen im letzten Bild vor dem nächsten, davor warten manche noch.
    const auto end = rng_.lower_bound(to);
    if (end == rng_.begin()) return std::nullopt;
    const auto& [frame, words] = *std::prev(end);
    return frame < from ? std::nullopt : std::optional(words);
}

std::string JungleCheck::figures(Bytes wram) {
    std::string out;
    int n = 0;
    for (std::uint16_t e = peek_u16(wram, kChain); e != 0 && n < kMaxFigures; e = peek_u16(wram, e + kNext), ++n) {
        const auto w = [&](std::size_t f) { return peek_u16(wram, e + f); };
        const auto b = [&](std::size_t f) { return static_cast<unsigned>(wram[e + f]); };
        out += std::format("{}{:04X}:{:04X}/{:04X}/{:04X}/{:02X}{:04X}/{:02X}{:04X}/{:04X}/{:04X}/{:04X}",
                           out.empty() ? "" : ",", e, w(0x1A), w(0x1C), w(0x3C), b(8), w(6), b(11), w(9), w(0x10),
                           w(0x12), w(0x22));
    }
    return out;
}

void JungleCheck::pass(std::uint32_t tick, Bytes wram_before) {
    if (wram_before.size() < script::kWramSize || !e2e_jungle_map(peek_u16(wram_before, script::kMap))) return;
    const auto it = want_.find(tick + 1);
    if (it == want_.end()) return;
    ++passes_;
    const std::string got = figures(wram_before);
    if (got == it->second) return;
    if (bad_++) return;
    first_tick_ = tick;
    first_ = std::format("Takt {:04X}: {} statt {}", tick, got, it->second);
}

}  // namespace evermore::test

#include "e2e_jungle.h"

#include <format>
#include <fstream>
#include <sstream>

#include "script/memory.h"

namespace evermore::test {

namespace {
constexpr std::uint16_t kJungleMap = 56;
constexpr std::size_t kChain = 0x3DDF, kNext = 0x5E;
constexpr int kMaxFigures = 40;
}  // namespace

bool JungleCheck::load(const std::filesystem::path& passes) {
    std::ifstream in(passes);
    for (std::string line; std::getline(in, line);) {
        if (line.find(" m=0038 ") == std::string::npos) continue;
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
    if (wram_before.size() < script::kWramSize || peek_u16(wram_before, script::kMap) != kJungleMap) return;
    const auto it = want_.find(tick + 1);
    if (it == want_.end()) return;
    ++passes_;
    const std::string got = figures(wram_before);
    if (got == it->second) return;
    if (!bad_++) first_ = std::format("Takt {:04X}: {} statt {}", tick, got, it->second);
}

}  // namespace evermore::test

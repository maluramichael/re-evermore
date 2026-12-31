#include "e2e_jungle.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <sstream>
#include "core/format.h"

#include "scene/effects.h"
#include "script/memory.h"
#include "support.h"

namespace evermore::test {

namespace {
constexpr std::size_t kShotOwner = 0x10;  // Platz belegt: Besitzer (scene/effects.h)
constexpr std::size_t kTimerWait = 0x0E9A;
constexpr std::size_t kChain = 0x3DDF, kNext = 0x5E;
constexpr int kMaxFigures = 40;
constexpr std::size_t kLowHpWarning[] = {0x006E, 0x0070};  // low_hp_warning (scene/hud.h)
// +$84 is the sort key of the display list ($8FC708), the output sorts by itself (docs/plan/s10-dschungel.md).
constexpr std::size_t kFigureBytes = 0x8E, kSortKey = 0x84;
// Züge in rng.txt, mit denen die Figuren eines Durchlaufs beginnen: Zeitgeber ($8FDBE3), Schnüffelpunkt ($8FDCCF).
constexpr std::string_view kFirstDraws[] = {"8FDBE3", "8FDCCF"};
}  // namespace

bool JungleCheck::load(const std::filesystem::path& passes) {
    std::ifstream in(passes);
    for (std::string line; evermore::test::read_line(in, line);) {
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
    for (std::string line; evermore::test::read_line(in, line);) {
        std::istringstream fields(line);
        int frame = 0;
        std::string pc, carry;
        std::uint64_t words = 0, word = 0;
        fields >> frame >> pc >> carry >> std::hex;
        for (int i = 0; i < 4; ++i) {
            fields >> word;
            words = words << 16 | (word & 0xFFFF);
        }
        if (fields && std::find(std::begin(kFirstDraws), std::end(kFirstDraws), pc) != std::end(kFirstDraws))
            rng_.emplace(frame, words);
    }
}

std::optional<IdleSearch> JungleCheck::search(int frame) const {
    const auto it = search_.find(frame);
    return it == search_.end() ? std::nullopt : std::optional(it->second);
}

bool JungleCheck::load_frames(const std::filesystem::path& frames) {
    // CMB_DUMP des Mitschnitts: die gemeinsamen Bereiche und dahinter der Zeitgeber des Jungen.
    const std::array<FightFrames::Range, 1> extra = {{{0x1460, 0x146F}}};
    return frames_.load(frames, extra);
}

std::optional<std::uint16_t> JungleCheck::timer(int frame) const {
    const std::vector<std::uint8_t>* want = frames_.at(frame);
    return want ? std::optional(peek_u16(*want, kTimerWait)) : std::nullopt;
}

void JungleCheck::refs(int frame, Bytes wram_before) {
    const std::vector<std::uint8_t>* want = frames_.at(frame);
    if (!want || wram_before.size() < script::kWramSize) return;
    constexpr std::size_t kBoyRefs = script::kBoyEntity + script::kEntityRefs;
    ++ref_passes_;
    const std::uint16_t got = peek_u16(wram_before, kBoyRefs), then = peek_u16(*want, kBoyRefs);
    if (got != then && !ref_bad_++) ref_first_ = evermore::format("Bild {}: {:04X} statt {:04X}", frame, got, then);
}

void JungleCheck::shots(int frame, Bytes wram_before) {
    const std::vector<std::uint8_t>* want = frames_.at(frame);
    if (!want || wram_before.size() < script::kWramSize) return;
    bool live = false;
    std::string differs;
    for (std::size_t slot = effect_list::kFirst; slot < effect_list::kEnd; slot += effect_list::kSize) {
        const std::size_t owner = slot + kShotOwner;
        if (peek_u16(wram_before, owner) == 0 && peek_u16(*want, owner) == 0) continue;
        live = true;
        for (std::size_t i = 0; i < effect_list::kSize && differs.empty(); i += 2)
            if (peek_u16(wram_before, slot + i) != peek_u16(*want, slot + i))
                differs = evermore::format("Bild {}: Platz ${:04X} +${:02X} {:04X} statt {:04X}", frame, slot, i,
                                           peek_u16(wram_before, slot + i), peek_u16(*want, slot + i));
    }
    if (!live) return;
    ++shot_passes_;
    if (!differs.empty() && !shot_bad_++) shot_first_ = differs;
}

void JungleCheck::blocks(int frame, Bytes wram_before, bool timer) {
    const std::vector<std::uint8_t>* want = frames_.at(frame);
    if (!want || wram_before.size() < script::kWramSize) return;
    ++block_passes_;
    const auto note = [&](const std::string& field, unsigned got, unsigned then) {
        if (got == then) return;
        FieldDiff& d = block_fields_[field];
        if (!d.count++) d.first = evermore::format("Bild {}: {:04X} statt {:04X}", frame, got, then);
    };
    for (const std::size_t at : kLowHpWarning)
        note(evermore::format("${:04X}", at), peek_u16(wram_before, at), peek_u16(*want, at));
    int n = 0;
    for (std::uint16_t e = peek_u16(*want, kChain); e != 0 && n < kMaxFigures; e = peek_u16(*want, e + kNext), ++n)
        for (std::size_t f = 0; f < kFigureBytes; f += 2)
            if (f != kSortKey)
                note(evermore::format("{:04X}+{:02X}", e, f), peek_u16(wram_before, e + f), peek_u16(*want, e + f));
    if (!timer) return;
    ++timer_passes_;
    const std::uint16_t got = peek_u16(wram_before, kTimerWait), then = peek_u16(*want, kTimerWait);
    if (got != then && !timer_bad_++) timer_first_ = evermore::format("Bild {}: {:04X} statt {:04X}", frame, got, then);
}

int JungleCheck::warning_bad() const {
    int bad = 0;
    for (const std::size_t at : kLowHpWarning) {
        const auto it = block_fields_.find(evermore::format("${:04X}", at));
        if (it != block_fields_.end()) bad += it->second.count;
    }
    return bad;
}

std::string JungleCheck::block_report() const {
    std::string out;
    for (const auto& [field, d] : block_fields_) out += evermore::format("; {} {} Mal, {}", field, d.count, d.first);
    return out;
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
        out += evermore::format("{}{:04X}:{:04X}/{:04X}/{:04X}/{:02X}{:04X}/{:02X}{:04X}/{:04X}/{:04X}/{:04X}",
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
    first_ = evermore::format("Takt {:04X}: {} statt {}", tick, got, it->second);
}

}  // namespace evermore::test

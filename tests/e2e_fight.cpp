#include "e2e_fight.h"

#include <array>
#include <fstream>
#include <sstream>
#include "core/format.h"

#include "check.h"
#include "re/filesystem.h"

namespace evermore {
namespace test {
namespace {

// Vom Anlegen der Bazooka (Prüfpunkt 73 bis zur Siegesszene, Prüfpunkt 95).
constexpr int kFirstFrame = 19233, kLastFrame = 22390;
// Das Ringmenü zwischen Prüfpunkt 78 und dem Kampf (Rundgang, Schritt S8).
constexpr int kRingFrom = 20156, kRingTo = 21218;

struct Watched {
    const char* name;
    std::size_t at;
    int bytes;
};
// Lied $0E4D, Waffe $0ABA, Angriff $0A3F, Kolbenschlag $146A, Munition $2345, besiegte Roboter $2865, Erfahrung des
// Jungen $0A49, Geld $0AC6, HP von Junge und Robotern; von den Robotern auch Zustand +$10, Ladung +$2E und Leine +$40
// (ihre Startwerte, wenn das Skript sie anlegt).
constexpr std::array<Watched, 17> kWatched = {{{"Lied $0E4D", 0x0E4D, 1},
                                               {"Waffe $0ABA", 0x0ABA, 2},
                                               {"Angriff $0A3F", 0x0A3F, 2},
                                               {"Kolbenschlag $146A", 0x146A, 2},
                                               {"Munition $2345", 0x2345, 1},
                                               {"besiegt $2865", 0x2865, 2},
                                               {"Erfahrung $0A49", 0x0A49, 4},
                                               {"Geld $0AC6", 0x0AC6, 4},
                                               {"HP Junge", 0x4EB3, 2},
                                               {"HP Roboter 2", 0x3F2B, 2},
                                               {"HP Roboter 3", 0x3FB9, 2},
                                               {"Zustand Roboter 2", 0x3F11, 2},
                                               {"Zustand Roboter 3", 0x3F9F, 2},
                                               {"Ladung Roboter 2", 0x3F2F, 2},
                                               {"Ladung Roboter 3", 0x3FBD, 2},
                                               {"Leine Roboter 2", 0x3F41, 2},
                                               {"Leine Roboter 3", 0x3FCF, 2}}};
constexpr std::size_t kChain = 0x3DDF, kNext = 0x5E;
constexpr int kChainWatched = 8;

}  // namespace

bool FirstFightCheck::counted(int frame) {
    return frame >= kFirstFrame && frame <= kLastFrame && (frame < kRingFrom || frame > kRingTo);
}

bool FirstFightCheck::load(const re::fs::path& dir) {
    constexpr std::array<FightFrames::Range, 1> kButt = {{{0x1460, 0x146F}}};  // $146A
    if (!frames_.load(dir / "frames.bin", kButt)) return false;
    std::ifstream in(dir / "snd.txt");
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        int frame = 0;
        std::string pc, cmd, param;
        s >> frame >> pc >> cmd >> param;
        if (!counted(frame) || (cmd != "04" && cmd != "30")) continue;
        sounds_wanted_.push_back(
            {frame, static_cast<int>(std::stoul(cmd, nullptr, 16)), static_cast<int>(std::stoul(param, nullptr, 16))});
    }
    return loaded();
}

std::vector<std::uint32_t> FirstFightCheck::watch(Bytes wram) {
    std::vector<std::uint32_t> out;
    out.reserve(kWatched.size() + kChainWatched);
    for (const Watched& w : kWatched)
        out.push_back(w.bytes == 1 ? wram[w.at] : w.bytes == 2 ? peek_u16(wram, w.at) : peek_u32(wram, w.at));
    std::uint16_t e = peek_u16(wram, kChain);
    for (int i = 0; i < kChainWatched; ++i) {
        out.push_back(e);
        if (e != 0) e = peek_u16(wram, e + kNext);
    }
    return out;
}

void FirstFightCheck::pass(int frame, const std::vector<std::uint32_t>& got) {
    const auto* original = frames_.at(frame);
    if (!original || frame < kFirstFrame || frame > kLastFrame) return;
    const std::vector<std::uint32_t> want = watch(*original);
    ++passes_;
    if (got == want) return;
    if (bad_++) return;
    for (std::size_t i = 0; i < want.size(); ++i)
        if (got[i] != want[i]) {
            const char* name = i < kWatched.size() ? kWatched[i].name : "Figurenkette $3DDF";
            first_ = evermore::format("zuerst Bild {}: {} {:X} statt {:X}", frame, name, got[i], want[i]);
            return;
        }
}

void FirstFightCheck::sounds(evermore::span<const SoundCommand> all, int pass_original, int pass_own) {
    for (; seen_ < all.size(); ++seen_) {
        const SoundCommand& command = all[seen_];
        const int frame = pass_original + command.frame - pass_own;
        if (counted(frame) && (command.cmd == 0x04 || command.cmd == 0x30))
            sounds_got_.push_back({frame, command.cmd, command.p0});
    }
}

void FirstFightCheck::report() const {
    check(passes_ > 0 && bad_ == 0,
          evermore::format("Erster Kampf: Lied, Werte, Zähler und Kette in {} von {} Durchläufen wie fight/p5 {}",
                           passes_ - bad_, passes_, first_));
    std::string heard;
    for (const Sound& s : sounds_got_) heard += evermore::format(" {}:{:02X}/{:02X}", s.frame, s.cmd, s.param);
    check(sounds_got_ == sounds_wanted_,
          evermore::format("Erster Kampf: Klänge $04/$30 mit Bild wie snd.txt ({} von {}):{}", sounds_got_.size(),
                           sounds_wanted_.size(), heard));
}

}  // namespace test
}  // namespace evermore

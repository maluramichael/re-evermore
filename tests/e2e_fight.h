#pragma once
// Der erste Kampf im Ablauftest (tests/test_e2e.cpp) gegen den Mitschnitt fight/p5 ab Prüfpunkt 73 (Aufruf im Kopf von
// tests/test_fight.cpp): nach jedem Durchlauf Lied, Waffe, Werte, Zähler, Belohnung und Figurenkette, dazu die Klänge
// $04 und $30 mit ihrem Bild. Ohne die Klänge des Ringmenüs.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "core/span.h"
#include "re/filesystem.h"

#include "core/bytes.h"
#include "fight_frames.h"
#include "scene/sound_command.h"

namespace evermore {
namespace test {

class FirstFightCheck {
public:
    bool load(const re::fs::path& dir);  // frames.bin und snd.txt
    bool loaded() const { return !sounds_wanted_.empty(); }
    // Die beobachteten Werte eines Abbilds.
    static std::vector<std::uint32_t> watch(Bytes wram);
    // Nach einem Durchlauf: got gegen das Ende des Bildes frame im Mitschnitt.
    void pass(int frame, const std::vector<std::uint32_t>& got);
    // Die neuen Tonbefehle der Karte (all: alle bisher). Der laufende Durchlauf begann im Bild pass_original des
    // Originals und im eigenen Bild pass_own.
    void sounds(evermore::span<const SoundCommand> all, int pass_original, int pass_own);
    void report() const;

private:
    struct Sound {
        int frame = 0;
        int cmd = 0, param = 0;
        bool operator==(const Sound& o) const { return frame == o.frame && cmd == o.cmd && param == o.param; }
        bool operator!=(const Sound& o) const { return !(*this == o); }
    };
    static bool counted(int frame);

    FightFrames frames_;
    std::vector<Sound> sounds_wanted_, sounds_got_;
    std::size_t seen_ = 0;
    int passes_ = 0, bad_ = 0;
    std::string first_;
};

}  // namespace test
}  // namespace evermore

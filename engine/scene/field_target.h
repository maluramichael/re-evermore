#pragma once
// Zielwahl des Ringmenüs ($8C8C6A, Eintrag Targeting und Gegenstände) auf dem Feld: Kandidaten aus der Zeichenkette der
// Figuren, das gewählte Ziel, der wippende Pfeil darüber und der Name für die Titelzeile. Ein Schritt ist ein
// Videobild, die Hauptschleife steht. Die Leerlaufschleife $8F97C8, die das Original dabei weiter ruft, fehlt wie sonst
// im Ring.
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "core/bytes.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"
#include "sprite/sprite_snes.h"

namespace evermore {

// Zustandsbits ($10), mit denen eine Figur nicht angegriffen werden kann ($8C89F6).
inline constexpr std::uint16_t kNotTargetable = 0x5006;

class FieldTarget {
public:
    // OBJ-Palette des Pfeils (Zeiger in Bank $90) und ihre Zeile ($8C8C86).
    static constexpr std::uint16_t kPalette = 0xA930;
    static constexpr int kPaletteRow = 3;
    // Who can be chosen ($05AD, $8C89F6). Mode bits: $0004 also off the screen, $0008 boy and dog, $0010 enemies,
    // $0020 figures with state bit 1, $0040 also held ones, $0400 only the dog, $0800 only the boy, $1000 only without
    // hit points, $0080 also without. Bit $0002 allows one target only, without it "all" stands between the last
    // and the first one; bit $2000 takes the three nearest to the boy when there are more.
    static constexpr std::uint16_t kFightMode = 0x0012;
    static constexpr std::size_t kLastTarget = 0x05AF;

    enum class Result : std::uint8_t { None, Cancelled, Chosen };
    struct Step {
        Result result = Result::None;
        bool changed = false;  // anderes Ziel: die Titelzeile neu
    };

    // rom muss länger leben.
    explicit FieldTarget(Bytes rom) : rom_(rom) {}

    // Pfeil laden und first, sonst den ersten Kandidaten wählen; false ohne Kandidaten.
    bool start(evermore::span<std::uint8_t> wram, std::uint16_t mode, std::uint16_t first);
    // $8E919A: the dog and shots of the boy go for the chosen target ($1451, $1453).
    void remember_for_fight(evermore::span<std::uint8_t> wram) const;
    // Tasten aus $0104: links und oben voriges, rechts und unten nächstes Ziel, Y zurück, B wählt.
    Step step(evermore::span<std::uint8_t> wram, std::uint16_t held);
    // Ein Takt der Pfeilanimation und der Pfeil über dem Ziel ($8C8C2D, $8C8C39).
    std::vector<SpriteDraw> draws(Bytes wram);
    // Name des Ziels aus seinem Werteblock, mit der abschließenden Null.
    std::vector<std::uint8_t> title(Bytes wram) const;
    std::uint16_t target() const { return targets_.empty() ? std::uint16_t{0} : targets_.front(); }
    const std::vector<std::uint16_t>& targets() const { return targets_; }  // more than one with "all"

private:
    std::vector<std::uint16_t> candidates(Bytes wram) const;
    void choose_all(Bytes wram, const std::vector<std::uint16_t>& from);
    void move(Bytes wram, const std::vector<std::uint16_t>& from, bool back);

    Bytes rom_;
    ActorBlock arrow_{};
    std::vector<std::uint16_t> targets_;
    std::uint16_t mode_ = kFightMode;
};

}  // namespace evermore

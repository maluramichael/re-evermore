#pragma once
// Zielwahl des Ringmenüs ($8C8C6A, Eintrag Targeting) auf dem Feld: Kandidaten aus der Zeichenkette der Figuren, das
// gewählte Ziel, der wippende Pfeil darüber und der Name für die Titelzeile. Ein Schritt ist ein Videobild, die
// Hauptschleife steht. Die Leerlaufschleife $8F97C8, die das Original dabei weiter ruft, fehlt wie sonst im Ring.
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

    enum class Result : std::uint8_t { None, Cancelled, Chosen };
    struct Step {
        Result result = Result::None;
        bool changed = false;  // anderes Ziel: die Titelzeile neu
    };

    // rom muss länger leben.
    explicit FieldTarget(Bytes rom) : rom_(rom) {}

    // Pfeil laden und das letzte Ziel ($05AF), sonst den ersten Kandidaten wählen; false ohne Kandidaten.
    bool start(evermore::span<std::uint8_t> wram);
    // Tasten aus $0104: links und oben voriges, rechts und unten nächstes Ziel, Y zurück, B wählt.
    Step step(evermore::span<std::uint8_t> wram, std::uint16_t held);
    // Ein Takt der Pfeilanimation und der Pfeil über dem Ziel ($8C8C2D, $8C8C39).
    std::vector<SpriteDraw> draws(Bytes wram);
    // Name des Ziels aus seinem Werteblock, mit der abschließenden Null.
    std::vector<std::uint8_t> title(Bytes wram) const;
    std::uint16_t target() const { return target_; }

private:
    std::vector<std::uint16_t> candidates(Bytes wram) const;

    Bytes rom_;
    ActorBlock arrow_{};
    std::uint16_t target_ = 0;
};

}  // namespace evermore

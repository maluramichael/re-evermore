#pragma once
// Zeichen der Ladung an der gesteuerten Figur ($8F950B, in der Hauptschleife nach den Figuren): beim Laden wird ihre
// Palette alle 16 Durchläufe für acht dunkler; ist die Ladung voll ($0B47 = 15 aus $8FCC00), blitzt sie hell und 14
// Durchläufe später kommt der Klang. $0B49 merkt, dass die Palette verändert ist.
#include <cstdint>
#include <optional>
#include "core/span.h"

#include "scene/actors.h"
#include "sprite/sprite_rom.h"

namespace evermore {

struct ChargeGlow {
    bool full_sound = false;               // Klang $18 ($8F9590, $8C8662)
    std::optional<ObjColorUpload> colors;  // neue Farben 1-15 der OBJ-Zeile 6 (Junge) bzw. 7 (Hund)
};

// Passes of the flash that are left, and not 0 while an effect works on the palette: then all of it stands.
inline constexpr std::size_t kChargeFullTimer = 0x0B47, kChargeGlowPaused = 0x0B4B;
inline constexpr std::uint16_t kChargeFullSound = 0x0018;

ChargeGlow charge_glow(evermore::span<std::uint8_t> wram, const SpriteRom& rom);

}  // namespace evermore

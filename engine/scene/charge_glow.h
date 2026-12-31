#pragma once
// Show charge on the controlled character ($8F950B, in the main loop after figures): while charging, darken its palette
// by eight every 16 passes; at full charge ($0B47 = 15 from $8FCC00), flash brightly and play a sound 14 passes later.
// $0B49 records that the palette has changed.
#include <cstdint>
#include <optional>
#include "core/span.h"

#include "scene/actors.h"
#include "sprite/sprite_rom.h"

namespace evermore {

struct ChargeGlow {
    bool full_sound = false;               // sound $18 ($8F9590, $8C8662)
    std::optional<ObjColorUpload> colors;  // new colors 1-15 of OBJ row 6 (Boy) or 7 (Dog)
};

// Passes of the flash that are left, and not 0 while an effect works on the palette: then all of it stands.
inline constexpr std::size_t kChargeFullTimer = 0x0B47, kChargeGlowPaused = 0x0B4B;
inline constexpr std::uint16_t kChargeFullSound = 0x0018;

ChargeGlow charge_glow(evermore::span<std::uint8_t> wram, const SpriteRom& rom);

}  // namespace evermore

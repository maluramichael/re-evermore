#pragma once
// SNES output for Game Over (state: scene/game_over): Colors calculated by $8EE1A8-$8EE3A2 on each step. The
// source is the initial copy of palette buffer $7E6187 ($7FB400), which has more entries than CGRAM in OBJ
// rows without a figure. The blend goes back into the buffer so the map's color cycles rotate the dimmed colors.
#include <array>
#include <cstdint>
#include "core/span.h"

#include "core/bytes.h"
#include "scene/actors.h"
#include "scene/field.h"
#include "scene/field_snes.h"

namespace evermore {

// $90D36F blends toward black: (c * light) >> 8 per channel, light 0 through 256.
std::uint16_t dim_color(std::uint16_t color, int light);

class GameOverSnes {
public:
    // Initial buffer: Map (field.palette) and OBJ colors in WRAM. hud: HUD colors from ROM ($C4:3EA4).
    GameOverSnes(const Field& field, Bytes wram, const HudAssets& hud);
    // Colors 16-223 (map and OBJ rows 0-5). As in $90D36F, the result goes to the buffer (field.palette, wram).
    void scene(int light, Field& field, ActorEngine& actors, evermore::span<std::uint8_t> wram) const;
    // Boy, dog (OBJ rows 6 and 7) and HUD. hud_out holds screen colors 8-15. As in $8EE39E, the other OBJ colors
    // are included and are now black.
    void party(int light, ActorEngine& actors, evermore::span<std::uint8_t> wram,
               std::array<std::uint16_t, 8>& hud_out) const;

private:
    std::array<std::uint16_t, 256> saved_{};
    std::array<std::uint16_t, 8> hud_;
};

}  // namespace evermore

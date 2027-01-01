#include "scene/field_snes.h"

#include <algorithm>

namespace evermore {
namespace {

// $8F8BC4-$8F9094: each tier grows one pixel higher on each side. The moving tip and
// outline use color 2, the new fill 1 and the completed tier 3 (masks at $8F90DA).
int bar_color(int tier, int progress, int x, int y) {
    const int rim = 3 - tier;
    if (y < rim) return 0;
    if (progress == 0x400) return y == rim ? 2 : 3;
    const int tip = progress / 32;
    if (x == tip) return 2;
    if (x < tip) return y == rim ? 2 : 1;
    if (tier == 1) return 0;
    // $8F8FD3 prepaints the outer rim of the last tier, then clips it only in the tip tile.
    if (y == rim) return tier == 3 && x / 8 != tip / 8 ? 2 : 0;
    return y == rim + 1 ? 2 : 3;
}

}  // namespace

std::array<std::uint8_t, 64> hud_charge_tiles(int charge) {
    const int value = std::clamp(charge, 0x401, 0x1000);
    const int tier = (value - 1) / 0x400;
    const int progress = value - tier * 0x400;
    std::array<std::uint8_t, 64> tiles{};
    // Four 2bpp tiles hold the right half. The tilemap mirrors them on the left.
    for (int x = 0; x < 32; ++x) {
        const auto bit = static_cast<std::uint8_t>(0x80 >> (x % 8));
        for (int y = 0; y < 4; ++y) {
            const int color = bar_color(tier, progress, x, y);
            for (const int row : {y, 7 - y}) {
                const auto at = static_cast<std::size_t>(16 * (x / 8) + 2 * row);
                if (color & 1) tiles[at] |= bit;
                if (color & 2) tiles[at + 1] |= bit;
            }
        }
    }
    return tiles;
}

}  // namespace evermore

#pragma once
// SNES colours (BGR555) to 32 bit, the only place for it (docs/conventions.md, "No duplicate code").
#include <cstdint>

namespace evermore {

// BGR555 (red in bits 0-4, blue in bits 10-14) to 0xFFRRGGBB. 5 bits stretched to 8 bits as (v << 3) | (v >> 2),
// exactly as Mesen2 outputs the picture (yardstick of the pixel comparisons).
constexpr std::uint32_t bgr555_to_argb(std::uint16_t c) {
    const std::uint32_t r = c & 31u, g = (c >> 5) & 31u, b = (c >> 10) & 31u;
    return 0xFF000000u | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
}

}  // namespace evermore

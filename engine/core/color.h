#pragma once
// SNES-Farben (BGR555) nach 32 Bit, die einzige Stelle dafür (docs/conventions.md, "Kein doppelter Code").
#include <cstdint>

namespace evermore {

// BGR555 (Rot in Bit 0-4, Blau in Bit 10-14) nach 0xFFRRGGBB. 5 Bit auf 8 Bit gestreckt als (v << 3) | (v >> 2),
// genau wie Mesen2 das Bild ausgibt (Maßstab der Pixelvergleiche).
constexpr std::uint32_t bgr555_to_argb(std::uint16_t c) {
    const std::uint32_t r = c & 31u, g = (c >> 5) & 31u, b = (c >> 10) & 31u;
    return 0xFF000000u | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
}

}  // namespace evermore

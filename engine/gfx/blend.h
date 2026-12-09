#pragma once
// Alphamischen für das Menü (#3769): Quelle über Ziel ("over"), Farben nicht vormultipliziert.
#include <algorithm>
#include <cstdint>

namespace evermore {

// d: Zielpunkt (ARGB), argb: Farbe der Quelle, a: Deckung der Quelle 0..255 (schon mit dem Alpha der Farbe verrechnet).
inline std::uint32_t blend_over(std::uint32_t d, std::uint32_t argb, std::uint32_t a) {
    if (a == 255) return argb | 0xFF000000u;
    const std::uint32_t da = d >> 24;
    if (da == 0) return a == 0 ? 0u : (a << 24) | (argb & 0x00FFFFFFu);  // nichts darunter: die Farbe selbst
    const std::uint32_t out_a = a + da * (255u - a) / 255u;
    std::uint32_t p = out_a << 24;
    for (int shift = 0; shift <= 16; shift += 8) {
        const std::uint32_t sc = (argb >> shift) & 255u, dc = (d >> shift) & 255u;
        const std::uint32_t c = out_a == 0 ? 0 : (sc * a * 255u + dc * da * (255u - a) + out_a * 127u) / (out_a * 255u);
        p |= std::min(c, 255u) << shift;
    }
    return p;
}

}  // namespace evermore

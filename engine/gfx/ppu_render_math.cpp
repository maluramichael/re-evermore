// Farbmathematik des Renderers ($2130/$2131/$2132): Clip auf Schwarz, Verhindern, Addieren oder Subtrahieren mit
// Nebenbild oder fester Farbe, Halbieren; Clip und Verhindern über das Farbfenster.
#include <algorithm>

#include "gfx/ppu_render_internal.h"

namespace evermore {
namespace ppu_internal {
namespace {

// Wirkt Clip oder Verhindern an einem Pixel, das inside (im Farbfenster) liegt oder nicht?
bool region_hit(MathRegion region, bool inside) {
    switch (region) {
        case MathRegion::Never:
            return false;
        case MathRegion::OutsideWindow:
            return !inside;
        case MathRegion::InsideWindow:
            return inside;
        case MathRegion::Always:
            return true;
    }
    return false;
}

std::uint16_t blend(std::uint16_t a, std::uint16_t other, bool subtract, int half) {
    int rgb[3];
    for (int k = 0; k < 3; ++k) {
        const int pa = (a >> (5 * k)) & 31, pb = (other >> (5 * k)) & 31;
        rgb[k] = subtract ? std::max(pa - pb, 0) >> half : std::min((pa + pb) >> half, 31);
    }
    return static_cast<std::uint16_t>(rgb[0] | (rgb[1] << 5) | (rgb[2] << 10));
}

}  // namespace

void PpuRenderer::color_math(const PpuLineConfig& c, PpuLinePixels& ln) const {
    const int wc = static_cast<int>(c.win_active[0][kColorLayer]) + static_cast<int>(c.win_active[1][kColorLayer]);
    for (int x = 0; x < kLineWidth; ++x) {
        const std::size_t i = static_cast<std::size_t>(x);
        const bool inside = masked(c, kColorLayer, wc, x);
        std::uint16_t& a = ln.main[i];
        int half = c.half ? 1 : 0;
        // Hauptbild auf Schwarz (beim Clip über das Fenster entfällt das Halbieren, bei "immer" nicht).
        if (c.clip == MathRegion::Always) {
            a = 0;
        } else if (region_hit(c.clip, inside)) {
            a = 0;
            half = 0;
        }
        if (!(ln.main_flags[i] & kMathFlag)) continue;
        if (region_hit(c.prevent, inside)) continue;
        std::uint16_t other = c.fixed;
        if (c.add_sub) {
            if (ln.sub_prio[i] > 0) {
                other = ln.sub[i];
            } else {
                half = 0;  // Nebenbild leer: feste Farbe, ohne Halbieren
            }
        }
        a = blend(a, other, c.subtract, half);
    }
}

}  // namespace ppu_internal
}  // namespace evermore

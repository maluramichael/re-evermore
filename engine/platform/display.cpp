#include "platform/display.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace evermore {

float display_scale(int screen_w, int screen_h, int virt_w, int virt_h, bool integer, bool allow_crop, float max_scale) {
    if (screen_w <= 0 || screen_h <= 0 || virt_w <= 0 || virt_h <= 0) return 1.0f;
    float s = std::min(static_cast<float>(screen_w) / static_cast<float>(virt_w),
                       static_cast<float>(screen_h) / static_cast<float>(virt_h));
    if (max_scale > 0 && s > max_scale) s = max_scale;
    if (integer && s >= 1) {
        const float down = std::floor(s), up = std::floor(s + 0.5f);
        const bool fits = static_cast<float>(virt_w) * up <= static_cast<float>(screen_w) * 1.1f &&
                          static_cast<float>(virt_h) * up <= static_cast<float>(screen_h) * 1.1f;
        const float k = (allow_crop && up > down && fits) ? up : down;
        if (k >= 0.75f * s) s = k;  // sonst gebrochen: abrunden würde zu klein
    }
    return s;
}

Rect display_rect(int screen_w, int screen_h, int virt_w, int virt_h, float scale) {
    Rect r;
    r.w = static_cast<int>(std::floor(static_cast<float>(virt_w) * scale + 1e-4f));
    r.h = static_cast<int>(std::floor(static_cast<float>(virt_h) * scale + 1e-4f));
    r.x = static_cast<int>(std::floor((screen_w - r.w) / 2.0));
    r.y = static_cast<int>(std::floor((screen_h - r.h) / 2.0));
    return r;
}

bool to_virtual(const Rect& r, int virt_w, int virt_h, int sx, int sy, int& vx, int& vy) {
    if (r.w <= 0 || r.h <= 0) return false;
    const int dx = sx - r.x, dy = sy - r.y;
    if (dx < 0 || dy < 0 || dx >= r.w || dy >= r.h) return false;
    vx = static_cast<int>(static_cast<long long>(dx) * virt_w / r.w);
    vy = static_cast<int>(static_cast<long long>(dy) * virt_h / r.h);
    return true;
}

Image border_source(const Image& frame) {
    Image out(kBorderW, kBorderH);
    if (frame.width <= 0 || frame.height <= 0) return out;
    for (int by = 0; by < kBorderH; ++by) {
        const int y0 = by * frame.height / kBorderH, y1 = std::max(y0 + 1, (by + 1) * frame.height / kBorderH);
        for (int bx = 0; bx < kBorderW; ++bx) {
            const int x0 = bx * frame.width / kBorderW, x1 = std::max(x0 + 1, (bx + 1) * frame.width / kBorderW);
            unsigned r = 0, g = 0, b = 0, n = 0;
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) {
                    const std::uint32_t p = frame.at(x, y);
                    r += (p >> 16) & 255;
                    g += (p >> 8) & 255;
                    b += p & 255;
                    ++n;
                }
            out.at(bx, by) = 0xFF000000u | (r / n) << 16 | (g / n) << 8 | (b / n);
        }
    }
    return out;
}

Image compose(const Image& frame, int target_w, int target_h, const Rect& r, BorderMode border) {
    Image out(target_w, target_h, 0xFF000000u);
    const Image src = border_source(frame);
    for (int y = 0; y < target_h; ++y) {
        for (int x = 0; x < target_w; ++x) {
            const int dx = x - r.x, dy = y - r.y;
            if (dx >= 0 && dy >= 0 && dx < r.w && dy < r.h) {
                out.at(x, y) = frame.at(dx * frame.width / r.w, dy * frame.height / r.h);
                continue;
            }
            if (border == BorderMode::Black) continue;
            // Bilinear wie der Sampler (Texelmitten bei +0,5), Rand geklemmt.
            const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(target_w) * kBorderW - 0.5f;
            const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(target_h) * kBorderH - 0.5f;
            const int u0 = static_cast<int>(std::floor(u)), v0 = static_cast<int>(std::floor(v));
            const float fu = u - static_cast<float>(u0), fv = v - static_cast<float>(v0);
            auto texel = [&](int tx, int ty, int shift) {
                tx = std::clamp(tx, 0, kBorderW - 1);
                ty = std::clamp(ty, 0, kBorderH - 1);
                return static_cast<float>((src.at(tx, ty) >> shift) & 255);
            };
            std::uint32_t p = 0xFF000000u;
            for (int shift = 0; shift <= 16; shift += 8) {
                const float c = (texel(u0, v0, shift) * (1 - fu) + texel(u0 + 1, v0, shift) * fu) * (1 - fv) +
                                (texel(u0, v0 + 1, shift) * (1 - fu) + texel(u0 + 1, v0 + 1, shift) * fu) * fv;
                p |= static_cast<std::uint32_t>(std::clamp(c * kBorderDim + 0.5f, 0.0f, 255.0f)) << shift;
            }
            out.at(x, y) = p;
        }
    }
    return out;
}

int choose_screen_mode(const std::vector<ScreenMode>& modes, int w, int h) {
    int best = -1;
    long long best_diff = 0;
    for (std::size_t i = 0; i < modes.size(); ++i) {
        const ScreenMode& m = modes[i];
        const long long diff = std::llabs(static_cast<long long>(m.w) * m.h - static_cast<long long>(w) * h) +
                               std::llabs(static_cast<long long>(m.w - w)) + std::llabs(static_cast<long long>(m.h - h));
        if (best < 0 || diff < best_diff ||
            (diff == best_diff && m.refresh > modes[static_cast<std::size_t>(best)].refresh)) {
            best = static_cast<int>(i);
            best_diff = diff;
        }
    }
    return best;
}

}  // namespace evermore

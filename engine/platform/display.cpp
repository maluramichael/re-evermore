#include "platform/display.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "gfx/ppu.h"

namespace evermore {

float display_scale(int screen_w, int screen_h, int virt_w, int virt_h, bool integer, bool allow_crop,
                    float max_scale) {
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

int wide_picture_width(int screen_w, int screen_h, bool integer, bool allow_crop) {
    if (screen_w <= 0 || screen_h <= 0) return kSnesWidth;
    const float s = display_scale(screen_w, screen_h, kSnesWidth, kSnesHeight, integer, allow_crop);
    return std::max(kSnesWidth, static_cast<int>(static_cast<float>(screen_w) / s));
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

namespace {

// Wie der Shader: Kanal = c + (o - c) * a / 255, gerundet; Alpha 0 lässt den Punkt, 255 ersetzt ihn.
void blend_overlay(const Image& overlay, Image& out) {
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            const std::uint32_t o = overlay.at(x, y);
            const std::uint32_t a = o >> 24;
            if (a == 0) continue;
            const std::uint32_t base = out.at(x, y);
            std::uint32_t p = 0xFF000000u;
            for (int shift = 0; shift <= 16; shift += 8) {
                const std::uint32_t c = (base >> shift) & 255u, oc = (o >> shift) & 255u;
                p |= ((c * (255u - a) + oc * a + 127u) / 255u) << shift;
            }
            out.at(x, y) = p;
        }
}

// Die unscharfen Ränder (Abschnitt 6) mit Tabellen statt Rechnung je Pixel: 1920x1080 braucht sonst mehr als ein Bild
// Zeit. Waagerecht gemischt wird je Quellzeile nur einmal (alle Zielzeilen derselben Quellzeile teilen es), senkrecht
// je Pixel; Rechnung und Reihenfolge sind die der einfachen Fassung in tests/test_window.cpp (compose_naive).
class BorderBlur {
public:
    // frame = nullptr: kein Blur (schwarze Ränder).
    BorderBlur(const Image* frame, int target_w, int target_h) : w_(target_w) {
        if (!frame) return;
        const Image src = border_source(*frame);
        const std::vector<Tap> tx = taps(target_w, kBorderW);
        ty_ = taps(target_h, kBorderH);
        across_.resize(static_cast<std::size_t>(kBorderH) * target_w * 3);
        for (int j = 0; j < kBorderH; ++j)
            for (int x = 0; x < target_w; ++x) {
                const Tap u = tx[static_cast<std::size_t>(x)];
                const std::uint32_t t0 = src.at(u.i0, j), t1 = src.at(u.i1, j);
                for (int ch = 0; ch < 3; ++ch) {
                    const int shift = ch * 8;
                    across_[(static_cast<std::size_t>(j) * target_w + x) * 3 + ch] =
                        static_cast<float>((t0 >> shift) & 255) * (1 - u.f) +
                        static_cast<float>((t1 >> shift) & 255) * u.f;
                }
            }
    }
    bool on() const { return !across_.empty(); }

    // Schreibt die Spalten [x0, x1) der Zeile y nach row.
    void row(int y, std::uint32_t* row, int x0, int x1) const {
        const Tap v = ty_[static_cast<std::size_t>(y)];
        const float* top = &across_[static_cast<std::size_t>(v.i0) * w_ * 3];
        const float* bottom = &across_[static_cast<std::size_t>(v.i1) * w_ * 3];
        const float keep = 1 - v.f;
        for (int x = x0; x < x1; ++x) {
            std::uint32_t p = 0xFF000000u;
            for (int ch = 0; ch < 3; ++ch) {
                const float c = top[x * 3 + ch] * keep + bottom[x * 3 + ch] * v.f;
                p |= static_cast<std::uint32_t>(std::clamp(c * kBorderDim + 0.5f, 0.0f, 255.0f)) << (ch * 8);
            }
            row[x] = p;
        }
    }

private:
    struct Tap {
        int i0, i1;  // zwei Texel, auf den Rand geklemmt
        float f;     // Gewicht des zweiten
    };
    static std::vector<Tap> taps(int n, int count) {
        std::vector<Tap> t(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) {
            const float u = (static_cast<float>(i) + 0.5f) / static_cast<float>(n) * static_cast<float>(count) - 0.5f;
            const int u0 = static_cast<int>(std::floor(u));
            t[static_cast<std::size_t>(i)] = {std::clamp(u0, 0, count - 1), std::clamp(u0 + 1, 0, count - 1),
                                              u - static_cast<float>(u0)};
        }
        return t;
    }

    int w_;
    std::vector<Tap> ty_;
    std::vector<float> across_;  // [Quellzeile][Spalte][Kanal]
};

}  // namespace

Image compose(const Image& frame, int target_w, int target_h, const Rect& r, BorderMode border, const Image* overlay) {
    Image out(target_w, target_h, 0xFF000000u);
    const BorderBlur blur(border == BorderMode::Blur ? &frame : nullptr, target_w, target_h);
    std::vector<int> sx(static_cast<std::size_t>(std::max(r.w, 0)));
    for (int i = 0; i < r.w; ++i) sx[static_cast<std::size_t>(i)] = i * frame.width / r.w;
    const int in_x0 = std::clamp(r.x, 0, target_w), in_x1 = std::clamp(r.x + r.w, 0, target_w);
    for (int y = 0; y < target_h; ++y) {
        std::uint32_t* row = &out.pixels[static_cast<std::size_t>(y) * target_w];
        const int dy = y - r.y;
        const bool in_y = dy >= 0 && dy < r.h;
        if (in_y) {
            const std::uint32_t* from = &frame.pixels[static_cast<std::size_t>(dy * frame.height / r.h) * frame.width];
            for (int x = in_x0; x < in_x1; ++x) row[x] = from[sx[static_cast<std::size_t>(x - r.x)]];
        }
        if (!blur.on()) continue;
        // Das Bild selbst ist schon gezeichnet: in seinen Zeilen nur links und rechts davon.
        blur.row(y, row, 0, in_y ? in_x0 : target_w);
        if (in_y) blur.row(y, row, in_x1, target_w);
    }
    if (overlay && overlay->width == target_w && overlay->height == target_h) blend_overlay(*overlay, out);
    return out;
}

void draw_performance(Image& window_picture, re::perf::Display* display) {
    if (!display) return;
    if (const re::perf::Image* i = display->image(window_picture.width, window_picture.height))
        re::perf::blend(*i, window_picture.pixels.data(), window_picture.width, window_picture.height,
                        window_picture.width);
}

}  // namespace evermore

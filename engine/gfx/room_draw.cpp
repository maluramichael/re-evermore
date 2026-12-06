#include "gfx/room_draw.h"

namespace evermore {
namespace {

// Ein 16x16-Kachelwort: chr (10 Bit, obere linke 8x8-Kachel), Palette (3 Bit), Priorität, H- und V-Spiegelung.
void draw_word(const Room& room, const std::uint32_t (&pal)[8][16], std::uint16_t word, int cx, int cy, Image& out) {
    const int chr0 = word & 0x3FF, row = (word >> 10) & 7;
    const bool hf = (word & 0x4000) != 0, vf = (word & 0x8000) != 0;
    for (int ty = 0; ty < 2; ++ty) {
        for (int tx = 0; tx < 2; ++tx) {
            const int c = chr0 + (tx ^ (hf ? 1 : 0)) + 16 * (ty ^ (vf ? 1 : 0));
            const std::size_t o = static_cast<std::size_t>(c) * 32;
            if (o + 32 > room.chars.size()) continue;
            for (int y = 0; y < 8; ++y) {
                const std::uint8_t p0 = room.chars[o + 2 * y], p1 = room.chars[o + 2 * y + 1];
                const std::uint8_t p2 = room.chars[o + 16 + 2 * y], p3 = room.chars[o + 17 + 2 * y];
                for (int x = 0; x < 8; ++x) {
                    const int bit = 7 - x;
                    const int v =
                        ((p0 >> bit) & 1) | ((p1 >> bit) & 1) << 1 | ((p2 >> bit) & 1) << 2 | ((p3 >> bit) & 1) << 3;
                    if (!v) continue;
                    const int px = cx + tx * 8 + (hf ? 7 - x : x);
                    const int py = cy + ty * 8 + (vf ? 7 - y : y);
                    if (px >= 0 && py >= 0 && px < out.width && py < out.height) out.at(px, py) = pal[row][v];
                }
            }
        }
    }
}

}  // namespace

Image draw_room_view(const Room& room, int x0, int y0, int w, int h) {
    Image out(w, h, 0xFF000000u);
    std::uint32_t pal[8][16];
    for (int r = 0; r < 8; ++r)
        for (int c = 0; c < 16; ++c)
            pal[r][c] = bgr555_to_argb(room.cgram[static_cast<std::size_t>(r)][static_cast<std::size_t>(c)]);
    for (int layer = 0; layer < 2; ++layer) {
        for (int cy = 0; cy < room.height; ++cy) {
            for (int cx = 0; cx < room.width; ++cx) {
                const int sx = cx * 16 - x0, sy = cy * 16 - y0;
                if (sx <= -16 || sy <= -16 || sx >= w || sy >= h) continue;
                const Stamp& s = room.stamp_at(cy * room.width + cx);
                draw_word(room, pal, layer == 0 ? s.bg2 : s.bg1, sx, sy, out);
            }
        }
    }
    return out;
}

Image draw_room(const Room& room) {
    return draw_room_view(room, 0, 0, room.width * 16, room.height * 16);
}

}  // namespace evermore

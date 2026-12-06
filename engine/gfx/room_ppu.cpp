#include "gfx/room_ppu.h"

#include <algorithm>

#include "gfx/ppu_render.h"

namespace evermore {
namespace {

constexpr int kChrByte = 0x4000;   // Zeichen der Karte im VRAM (Wort $2000)
constexpr int kBg1Map = 0x0000;    // Wortadressen der Tilemaps
constexpr int kBg2Map = 0x0400;

void put_word(PpuState& s, int word, std::uint16_t v) {
    s.vram[static_cast<std::size_t>(word) * 2] = static_cast<std::uint8_t>(v);
    s.vram[static_cast<std::size_t>(word) * 2 + 1] = static_cast<std::uint8_t>(v >> 8);
}

// Eine 16x16-Kachel aus vier leeren 8x8-Zeichen für Zellen außerhalb der Karte (dort bleibt das Bild schwarz).
int blank_chr(const Room& room) {
    auto empty = [&](int c) {
        const std::size_t o = static_cast<std::size_t>(c) * 32;
        if (o + 32 > room.chars.size()) return false;
        return std::all_of(room.chars.begin() + static_cast<std::ptrdiff_t>(o),
                           room.chars.begin() + static_cast<std::ptrdiff_t>(o + 32), [](std::uint8_t b) { return b == 0; });
    };
    for (int c = 0; c + 17 < 1024; ++c)
        if ((c & 15) != 15 && empty(c) && empty(c + 1) && empty(c + 16) && empty(c + 17)) return c;
    return 0;
}

}  // namespace

PpuState room_view_state(const Room& room, int x, int y) {
    PpuState s;
    std::copy(room.chars.begin(), room.chars.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(room.chars.size(), 0x8000)),
              s.vram.begin() + kChrByte);
    for (std::size_t r = 0; r < 8; ++r)
        for (std::size_t c = 0; c < 16; ++c) s.cgram[r * 16 + c] = room.cgram[r][c];
    const std::uint16_t blank = static_cast<std::uint16_t>(blank_chr(room));
    // 32x32 Kacheln zu 16 Pixeln: 512x512, genug für den 256x224-Ausschnitt samt angeschnittener Zellen.
    const int cx0 = (x >> 4) - 1, cy0 = (y >> 4) - 1;
    for (int cy = cy0; cy < cy0 + 32; ++cy) {
        for (int cx = cx0; cx < cx0 + 32; ++cx) {
            const int slot = ((cy & 31) << 5) | (cx & 31);
            std::uint16_t w1 = blank, w2 = blank;
            if (cx >= 0 && cy >= 0 && cx < room.width && cy < room.height) {
                const Stamp& st = room.stamp_at(cy * room.width + cx);
                w1 = st.bg1;
                w2 = st.bg2;
            }
            put_word(s, kBg1Map + slot, w1);
            put_word(s, kBg2Map + slot, w2);
        }
    }
    PpuRegs& r = s.regs;
    r.inidisp = 0x0F;
    r.bgmode = 0x39;  // Mode 1, BG3-Priorität, BG1 und BG2 mit 16x16-Kacheln (wie im Spiel)
    r.bgsc[0] = static_cast<std::uint8_t>(kBg1Map >> 8);
    r.bgsc[1] = static_cast<std::uint8_t>(kBg2Map >> 8);
    r.bg12nba = 0x22;
    r.tm = 0x03;
    for (int i = 0; i < 2; ++i) {
        r.hofs[static_cast<std::size_t>(i)] = static_cast<std::uint16_t>(x & 0x3FF);
        r.vofs[static_cast<std::size_t>(i)] = static_cast<std::uint16_t>((y - 1) & 0x3FF);  // PPU zeigt Zeile VOFS + 1
    }
    return s;
}

Image draw_room_ppu(const Room& room) {
    const int w = room.width * 16, h = room.height * 16;
    Image out(w, h);
    for (int vy = 0; vy < h; vy += kPpuHeight) {
        for (int vx = 0; vx < w; vx += kPpuWidth) {
            const int x = w >= kPpuWidth ? std::min(vx, w - kPpuWidth) : 0;
            const int y = h >= kPpuHeight ? std::min(vy, h - kPpuHeight) : 0;
            const Image view = render(room_view_state(room, x, y));
            for (int py = 0; py < kPpuHeight && y + py < h; ++py)
                for (int px = 0; px < kPpuWidth && x + px < w; ++px) out.at(x + px, y + py) = view.at(px, py);
        }
    }
    return out;
}

}  // namespace evermore

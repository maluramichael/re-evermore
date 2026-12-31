#include "text/window_snes.h"

#include <algorithm>

#include "core/bytes.h"
#include "text/rom_read.h"

namespace evermore {
namespace {

// The game addresses the $7F:C800 mirror linearly (row * 64 + col * 2, $8CB0AC, $8CB1E1, $8CBA0E). Writes past
// column 31 wrap to the start of the next row. Writes outside the 32x32 tilemap are ignored here. The original
// would write past the mirror, but none of the windows in the scenes checked reach that far.
void put_map(evermore::span<std::uint8_t> vram, int map_word, int row, int col, std::uint16_t v) {
    const int entry = row * 32 + col;
    if (entry < 0 || entry >= 32 * 32) return;
    const std::size_t at = static_cast<std::size_t>(map_word) * 2 + static_cast<std::size_t>(entry) * 2;
    if (at + 1 < vram.size()) write_u16(vram, at, v);
}

// $8CA960: For each glyph column, work row by row. The 16-bit value byte << (8 - x & 7) spans the current tile
// column (high byte) and the next (low byte). The shadow uses value >> 1 one row down. The glyph uses color 1
// and the shadow color 2. Inverted ($8CAAA6), the shadow uses color 1 and the glyph color 2. Color 3 sets both planes.
void blit(std::vector<std::uint8_t>& b, int win_width, int win_height, const PlacedGlyph& g) {
    const int hp = win_height * 8;
    const int shift = g.x & 7, col = g.x >> 3;
    const unsigned f = g.style;
    for (int c = 0; c < g.columns; ++c) {
        if (c > 0 && c * 8 >= g.glyph.width) break;
        for (int r = 0; r < g.height; ++r) {
            const unsigned byte = (g.glyph.rows[static_cast<std::size_t>(r)] >> (8 - 8 * c)) & 0xFF;
            const unsigned v = (byte << (8 - shift)) & 0xFFFF;
            const unsigned sh = v >> 1;
            for (int part = 0; part < 2; ++part) {
                const int tc = col + c + part;
                if (tc >= win_width) continue;
                const auto gb = static_cast<std::uint8_t>(part ? v & 0xFF : v >> 8);
                const auto sb = static_cast<std::uint8_t>(part ? sh & 0xFF : sh >> 8);
                const std::size_t o = static_cast<std::size_t>(tc) * static_cast<std::size_t>(hp) * 2 +
                                      static_cast<std::size_t>(g.y + r) * 2;
                if (o + 1 >= b.size()) continue;
                const bool row_below = o + 3 < b.size();  // the shadow row still fits in the buffer
                const bool shadow = !(f & kTextNoShadow) && row_below;
                const std::size_t s_on = (f & kTextInverted) ? o + 2 : o + 3,
                                  s_off = (f & kTextInverted) ? o + 3 : o + 2;
                if (shadow) {
                    b[s_off] &= static_cast<std::uint8_t>(~sb);
                    b[s_on] |= sb;
                }
                if (f & kTextInverted) {
                    b[o] &= static_cast<std::uint8_t>(~gb);
                    b[o + 1] |= gb;
                } else if (f & kTextColor3) {
                    b[o + 1] |= gb;
                    b[o] |= gb;
                } else {
                    b[o + 1] &= static_cast<std::uint8_t>(~gb);
                    b[o] |= gb;
                }
            }
        }
    }
}

// $8CACE6: Restore the base pattern where a selection cursor was drawn.
void erase(std::vector<std::uint8_t>& b, int win_height, const WindowPattern& pattern, const PlacedGlyph& g) {
    const auto stride = static_cast<std::size_t>(win_height) * 16;
    for (int x = g.x; x <= g.x + g.glyph.width; ++x) {
        const auto bit = static_cast<std::uint8_t>(0x80 >> (x & 7));
        for (int r = 0; r <= g.height; ++r) {
            const std::size_t o = static_cast<std::size_t>(x >> 3) * stride + static_cast<std::size_t>(g.y + r) * 2;
            for (std::size_t i = o; i < o + 2 && i < b.size(); ++i)
                b[i] = static_cast<std::uint8_t>((b[i] & ~bit) | (pattern[i & 15] & bit));
        }
    }
}

}  // namespace

WindowPattern window_pattern(Bytes rom, std::uint16_t offset) {
    WindowPattern p{};
    const auto b = rom_bytes(rom, kFontBank + offset, p.size());
    std::copy(b.begin(), b.end(), p.begin());
    return p;
}

std::vector<std::uint8_t> text_window_tiles(const TextWindow& w, const WindowPattern& pattern) {
    std::vector<std::uint8_t> b(16 * static_cast<std::size_t>(w.width) * static_cast<std::size_t>(w.height));
    for (std::size_t i = 0; i < b.size(); ++i) b[i] = pattern[i & 15];
    for (const PlacedGlyph& g : w.glyphs) {
        if (g.style & kTextErase)
            erase(b, w.height, pattern, g);
        else
            blit(b, w.width, w.height, g);
    }
    return b;
}

void text_window_upload(const TextWindow& w, const WindowPattern& pattern, const WindowPlacement& p,
                        evermore::span<std::uint8_t> vram) {
    const auto tiles = text_window_tiles(w, pattern);
    const std::size_t base = static_cast<std::size_t>(p.vram_word) * 2;
    for (std::size_t i = 0; i < tiles.size() && base + i < vram.size(); ++i) vram[base + i] = tiles[i];
}

void text_window_tilemap(const TextWindow& w, const WindowPlacement& p, evermore::span<std::uint8_t> vram, int map_word,
                         int rows) {
    const auto first = static_cast<std::uint16_t>((p.vram_word >> 3) | 0x2000 | p.attr);
    for (int c = 0; c < w.width; ++c)
        for (int r = 0; r < (rows > 0 ? rows : w.height); ++r)
            put_map(vram, map_word, p.map_row + r, p.map_col + c, static_cast<std::uint16_t>(first + c * w.height + r));
}

void text_window_close_map(const TextWindow& w, const WindowPlacement& p, evermore::span<std::uint8_t> vram,
                           int map_word) {
    for (int r = -1; r <= w.height; ++r)
        for (int c = -1; c <= w.width; ++c) put_map(vram, map_word, p.map_row + r, p.map_col + c, kBg3ClosedEntry);
}

void text_border(evermore::span<std::uint8_t> vram, int col, int row, int cols, int rows, int map_word, bool selected) {
    auto put = [&](int r, int c, int part) {
        put_map(vram, map_word, r, c,
                static_cast<std::uint16_t>(selected ? kBorderSelected - part : kBorderTile + part));
    };
    for (int c = 0; c < cols; ++c) {
        put(row, col + c, c == 0 ? 0 : c == cols - 1 ? 2 : 1);
        put(row + rows - 1, col + c, c == 0 ? 5 : c == cols - 1 ? 7 : 6);
    }
    for (int r = 1; r < rows - 1; ++r) {
        put(row + r, col, 3);
        put(row + r, col + cols - 1, 4);
    }
}

void text_window_border(const TextWindow& w, const WindowPlacement& p, evermore::span<std::uint8_t> vram,
                        int map_word) {
    text_border(vram, p.map_col - 1, p.map_row - 1, w.width + 2, w.height + 2, map_word);
}

void text_window_frame(const TextWindow& w, const WindowPlacement& p, evermore::span<std::uint8_t> vram, int map_word) {
    constexpr std::uint16_t kMirrorX = 0x4000, kMirrorY = 0x8000;
    const int last = w.width + 1;  // rightmost border column
    // Top row: corner, joint, bar, center piece. The right half mirrors the left.
    for (int i = 0; i <= last; ++i) {
        const int from_edge = std::min(i, last - i);
        const int part = from_edge < 2 ? from_edge : from_edge == w.width / 2 ? 3 : 2;
        const auto top = static_cast<std::uint16_t>((kFrameTile + part) | (i > last / 2 ? kMirrorX : 0));
        put_map(vram, map_word, p.map_row - 1, p.map_col - 1 + i, top);
        put_map(vram, map_word, p.map_row + w.height, p.map_col - 1 + i, static_cast<std::uint16_t>(top | kMirrorY));
    }
    for (int r = 0; r < w.height; ++r) {
        const bool end = r == 0 || r == w.height - 1;
        auto left = static_cast<std::uint16_t>(kFrameTile + (end ? 4 : 5));
        if (end && r != 0) left = static_cast<std::uint16_t>(left | kMirrorY);
        put_map(vram, map_word, p.map_row + r, p.map_col - 1, left);
        put_map(vram, map_word, p.map_row + r, p.map_col + w.width, static_cast<std::uint16_t>(left | kMirrorX));
    }
}

}  // namespace evermore

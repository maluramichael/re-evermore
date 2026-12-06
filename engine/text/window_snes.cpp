#include "text/window_snes.h"

#include "core/bytes.h"

namespace evermore {
namespace {

void put_map(std::span<std::uint8_t> vram, int map_word, int row, int col, std::uint16_t v) {
    if (row < 0 || row >= 32 || col < 0 || col >= 32) return;
    const std::size_t at = static_cast<std::size_t>(map_word) * 2 + static_cast<std::size_t>(row * 32 + col) * 2;
    if (at + 1 < vram.size()) write_u16(vram, at, v);
}

}  // namespace

void text_window_upload(const TextWindow& w, const WindowPlacement& p, std::span<std::uint8_t> vram) {
    const std::size_t base = static_cast<std::size_t>(p.vram_word) * 2;
    for (std::size_t i = 0; i < w.tiles.size() && base + i < vram.size(); ++i) vram[base + i] = w.tiles[i];
}

void text_window_tilemap(const TextWindow& w, const WindowPlacement& p, std::span<std::uint8_t> vram, int map_word) {
    const auto first = static_cast<std::uint16_t>((p.vram_word >> 3) | 0x2000 | p.attr);
    for (int c = 0; c < w.width; ++c)
        for (int r = 0; r < w.height; ++r)
            put_map(vram, map_word, p.map_row + r, p.map_col + c, static_cast<std::uint16_t>(first + c * w.height + r));
}

void text_border(std::span<std::uint8_t> vram, int col, int row, int cols, int rows, int map_word, bool selected) {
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

void text_window_border(const TextWindow& w, const WindowPlacement& p, std::span<std::uint8_t> vram, int map_word) {
    text_border(vram, p.map_col - 1, p.map_row - 1, w.width + 2, w.height + 2, map_word);
}

}  // namespace evermore

#pragma once
// SNES output for text windows: TextWindow tiles in the game's 2bpp format (background tile, then glyphs
// written to bitplanes as in $8CA960), VRAM positions and tilemap entries (window fields $14, $16, $1A, $26,
// $28), and borders. Output without SNES limits uses TextWindow::glyphs directly.
#include <array>
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "text/window.h"

namespace evermore {

constexpr int kTextMapWord = 0x0800;               // window BG tilemap in VRAM (word address), mirror $7F:C800
constexpr std::uint16_t kBorderTile = 0x0BF0;      // border: 0BF0 upper left ... 0BF7 lower right, palette 2
constexpr std::uint16_t kBorderSelected = 0xCBF7;  // $8CBA8C: same tiles mirrored, $CBF7 minus part index

constexpr std::uint16_t kFrameTile = 0x2570;  // decorative frame: characters $170-$175, palette 1, priority

constexpr std::uint16_t kBg3ClosedEntry = 0x03FF;  // blank tile without priority, used by $8CB1AC when closing a window

// Window background tile ($26, offset in bank $C4). 0x1F64 is pattern 0 (16 zero bytes, blank).
constexpr std::uint16_t kWindowPattern0 = 0x1F64;
using WindowPattern = std::array<std::uint8_t, 16>;

// Background tile at offset in bank $C4. Extraction throws if the ROM is too short.
WindowPattern window_pattern(Bytes rom, std::uint16_t offset = kWindowPattern0);

// Window tiles in the game's WRAM buffer layout: 16 * width * height bytes, column-major.
std::vector<std::uint8_t> text_window_tiles(const TextWindow& w, const WindowPattern& pattern);

struct WindowPlacement {
    int map_row = 0;                          // $14 tilemap row of the upper-left tile
    int map_col = 0;                          // $16 tilemap column
    int vram_word = 0;                        // $1A word address of the first tile
    std::uint16_t attr = 0;                   // $28 extra bits for tilemap entries (palette, mirroring)
    std::uint16_t pattern = kWindowPattern0;  // $26 background tile in bank $C4
};

// Write the window tiles at vram_word * 2 in VRAM (64 KiB, byte addresses).
void text_window_upload(const TextWindow& w, const WindowPattern& pattern, const WindowPlacement& p,
                        evermore::span<std::uint8_t> vram);
// Window tilemap entries like $8CB0A0: (vram_word >> 3 | 0x2000 | attr) + column * height + row at
// (map_row + row, map_col + column) in the 32x32 tilemap at map_word. Windows and borders
// walk linearly through the tilemap: past column 31, column 0 of the next row follows.
// rows: write only this many initial rows while opening, or all rows if 0.
void text_window_tilemap(const TextWindow& w, const WindowPlacement& p, evermore::span<std::uint8_t> vram,
                         int map_word = kTextMapWord, int rows = 0);
// Close like $8CB1AC: set the window and its one-tile border to blank tile $03FF.
void text_window_close_map(const TextWindow& w, const WindowPlacement& p, evermore::span<std::uint8_t> vram,
                           int map_word = kTextMapWord);
// Draw the border around (col, row, cols, rows), including the frame, as in $8CBA0E. selected follows $8CBA8C
// (highlighted in the load menu).
void text_border(evermore::span<std::uint8_t> vram, int col, int row, int cols, int rows, int map_word = kTextMapWord,
                 bool selected = false);
// Frame exactly around the window (one tile outside).
void text_window_border(const TextWindow& w, const WindowPlacement& p, evermore::span<std::uint8_t> vram,
                        int map_word = kTextMapWord);

// Decorative frame for a window without bit 0 in +$2A ($8CB426, ring menu title window), one tile outside, with
// the characters of the chosen frame style. Verified for even widths (28).
void text_window_frame(const TextWindow& w, const WindowPlacement& p, evermore::span<std::uint8_t> vram,
                       int map_word = kTextMapWord);

}  // namespace evermore

#pragma once
// The two Secret of Evermore text fonts (Europe ROM), read as the font selection at $8CA144 does.
//
// The script command for the font takes the offset from table $8C:EAE7 (0x0000, 0x0FA2) and calls $8CA144:
// header [height][columns] in bank $C4, then 160 glyphs of height * columns bytes (column-major, one byte per row,
// 1bpp, bit 7 left), then 160 width bytes. The renderer $8CA960 gets glyph code - 0x20 (or code - 0x59 from
// 0xC0) and draws the second 8-pixel column only if the width is greater than 8.
#include <array>
#include <cstdint>
#include <vector>

#include "codec/codecs.h"

namespace evermore {

constexpr std::size_t kFontBank = 0x040000;         // $C4:0000
constexpr std::size_t kFontOffsetTable = 0x0CEAE7;  // $8C:EAE7, two words
constexpr int kFontCount = 2;
constexpr int kFontGlyphs = 160;

struct Glyph {
    std::uint8_t width = 0;                // Vorschub in Pixeln (ohne Zeichenabstand des Fensters)
    std::array<std::uint16_t, 16> rows{};  // bit 15 = left pixel, height rows are valid
};

struct Font {
    int height = 0;   // Zeilen je Glyphe ($0B3D)
    int columns = 0;  // 8-Pixel-Spalten je Glyphe ($0B43)
    std::vector<Glyph> glyphs;
};

// Schrift 0 (Dialog) oder 1 (schmal). Ausnahme bei kaputten Daten.
Font read_font(Bytes rom, int index);
// Glyphenindex eines Zeichencodes wie $8CA960: 0x20-0xBF -> code - 0x20, ab 0xC0 -> code - 0x59; -1 sonst.
int glyph_index(std::uint8_t code);

}  // namespace evermore

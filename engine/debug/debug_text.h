#pragma once
// Small built-in bitmap font (3x5 pixels, ASCII 32 to 95, lower case as upper case) for the developer overlay.
// It is drawn into the finished picture after the renderer, never into the PpuState: the overlay is not part of the
// game state and shows up in no comparison with the oracle.
#include <cstdint>
#include <string_view>

#include "gfx/image.h"

namespace evermore::debug {

constexpr int kGlyphWidth = 3;
constexpr int kGlyphHeight = 5;
constexpr int kCellWidth = kGlyphWidth + 1;  // one pixel spacing
constexpr int kCellHeight = kGlyphHeight + 1;

// Bit pattern of a character: five rows of three bits, row 0 in bits 14-12, left pixel in the highest bit each.
// Unknown characters give a filled box.
std::uint16_t glyph_bits(char c);

// Text from (x, y) in color argb, every pixel scale x scale big (the slot menu draws double), cut off at the
// picture edge. Returns the width in pixels.
int draw_text(Image& img, int x, int y, std::string_view text, std::uint32_t argb, int scale = 1);

// Darken a rectangle (background of the overlay), cut off at the picture edge.
void darken(Image& img, int x, int y, int w, int h);
// Fill a rectangle, cut off at the picture edge.
void fill_rect(Image& img, int x, int y, int w, int h, std::uint32_t argb);
// Copy src in with the upper left corner at (x, y), cut off at the picture edge.
void blit(Image& img, const Image& src, int x, int y);

}  // namespace evermore::debug

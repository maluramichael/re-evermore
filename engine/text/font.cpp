#include "text/font.h"

#include <stdexcept>

namespace evermore {
namespace {

std::uint8_t at(Bytes rom, std::size_t i) {
    if (i >= rom.size()) throw std::out_of_range("read past the end of the ROM");
    return rom[i];
}

}  // namespace

Font read_font(Bytes rom, int index) {
    if (index < 0 || index >= kFontCount) throw std::out_of_range("font index out of range");
    const std::size_t t = kFontOffsetTable + 2 * static_cast<std::size_t>(index);
    const std::size_t base = kFontBank + (at(rom, t) | at(rom, t + 1) << 8);
    Font f;
    f.height = at(rom, base);
    f.columns = at(rom, base + 1);
    if (f.height < 1 || f.height > 16 || f.columns < 1 || f.columns > 2) throw std::runtime_error("font header broken");
    const std::size_t per_glyph = static_cast<std::size_t>(f.height) * static_cast<std::size_t>(f.columns);
    const std::size_t glyphs = base + 2;
    const std::size_t widths = glyphs + kFontGlyphs * per_glyph;  // $92 = $0B41 + 0xA0 * $0B3F
    f.glyphs.resize(kFontGlyphs);
    for (int g = 0; g < kFontGlyphs; ++g) {
        Glyph& gl = f.glyphs[g];
        gl.width = at(rom, widths + g);
        for (int c = 0; c < f.columns; ++c)
            for (int r = 0; r < f.height; ++r) {
                const unsigned v = at(rom, glyphs + g * per_glyph + static_cast<std::size_t>(c * f.height + r));
                gl.rows[r] = static_cast<std::uint16_t>(gl.rows[r] | v << (8 - 8 * c));
            }
    }
    return f;
}

int glyph_index(std::uint8_t code) {
    if (code >= 0x20 && code < 0xC0) return code - 0x20;
    if (code >= 0xC0) {
        const int g = code - 0x59;
        return g < kFontGlyphs ? g : -1;
    }
    return -1;
}

}  // namespace evermore

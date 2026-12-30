// TextPainter on Linux, on anvil::text. Windows (GDI) and macOS (Core Text) have painters of their own.
#include <re/system_font.h>

#include "core/utf8.h"
#include "gfx/blend.h"
#include "ui/text_painter.h"

namespace evermore::ui {

struct TextPainter::Font {
    re::SystemFont system;
};

// Semi condensed: without Segoe UI the fallback is mostly DejaVu Sans, much wider, and the tabs of the menu ran into
// each other.
TextPainter::TextPainter(int height, Weight weight, const wchar_t* face)
    : font_(std::make_shared<const Font>(
          Font{re::SystemFont(narrow(face), height, {weight == Weight::Bold, true, re::FontHeight::Pixels})})),
      height_(height) {}

int TextPainter::width(std::string_view text) const {
    return font_->system.width(text);
}

void TextPainter::draw(Image& dst, Point at, std::string_view text, std::uint32_t argb) const {
    const int baseline = at.y + font_->system.ascent();
    const std::uint32_t base_alpha = argb >> 24;
    font_->system.draw(text, [&](int x, int y, std::uint8_t covered) {
        const int ox = at.x + 1 + x, oy = baseline + y;  // 1 pixel of margin on the left, as GDI
        if (ox < 0 || oy < 0 || ox >= dst.width || oy >= dst.height) return;
        const std::uint32_t a = covered * base_alpha / 255u;
        if (a != 0) dst.at(ox, oy) = blend_over(dst.at(ox, oy), argb, a);
    });
}

}  // namespace evermore::ui

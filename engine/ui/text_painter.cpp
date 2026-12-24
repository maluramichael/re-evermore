#include "ui/text_painter.h"

#include <windows.h>

#include <algorithm>
#include <vector>

#include "core/utf8.h"
#include "gfx/blend.h"
#include "re/string_view.h"

namespace evermore {
namespace ui {

struct TextPainter::Font {
    HDC dc;
    HFONT font;
    HFONT old_font;

    Font(int height, Weight weight, const wchar_t* face)
        : dc(CreateCompatibleDC(nullptr)),
          font(CreateFontW(-height, 0, 0, 0, weight == Weight::Bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                           DEFAULT_PITCH | FF_SWISS, face)),
          old_font(static_cast<HFONT>(SelectObject(dc, font))) {}
    ~Font() {
        SelectObject(dc, old_font);
        DeleteObject(font);
        DeleteDC(dc);
    }
    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;
    Font(Font&&) = delete;
    Font& operator=(Font&&) = delete;
};

namespace {

// Zeichnet den Text weiß auf Schwarz in ein DIB der Größe tw x th; der Rotkanal ist die Deckung (0..255 je Pixel).
std::vector<std::uint8_t> render_coverage(HDC dc, const std::wstring& w, int tw, int th) {
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = tw;
    bi.bmiHeader.biHeight = -th;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) return {};
    const auto count = static_cast<std::size_t>(tw) * static_cast<std::size_t>(th);
    HGDIOBJ old = SelectObject(dc, bmp);
    std::fill_n(static_cast<std::uint32_t*>(bits), count, 0u);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    TextOutW(dc, 1, 0, w.c_str(), static_cast<int>(w.size()));
    GdiFlush();
    std::vector<std::uint8_t> out(count);
    const auto* src = static_cast<const std::uint32_t*>(bits);
    for (std::size_t i = 0; i < count; ++i) out[i] = static_cast<std::uint8_t>((src[i] >> 16) & 255u);
    SelectObject(dc, old);
    DeleteObject(bmp);
    return out;
}

}  // namespace

TextPainter::TextPainter(int height, Weight weight, const wchar_t* face)
    : font_(std::make_shared<const Font>(height, weight, face)), height_(height) {}

int TextPainter::width(re::string_view text) const {
    const std::wstring w = widen(text);
    SIZE size = {};
    GetTextExtentPoint32W(font_->dc, w.c_str(), static_cast<int>(w.size()), &size);
    return size.cx;
}

void TextPainter::draw(Image& dst, Point at, re::string_view text, std::uint32_t argb) const {
    const std::wstring w = widen(text);
    const int tw = width(text) + 2, th = height_ + height_ / 2;
    if (w.empty() || tw <= 2) return;
    const std::vector<std::uint8_t> coverage = render_coverage(font_->dc, w, tw, th);
    if (coverage.empty()) return;
    const std::uint32_t base_alpha = argb >> 24;
    for (int i = 0; i < tw * th; ++i) {
        const int ox = at.x + i % tw, oy = at.y + i / tw;
        if (ox < 0 || oy < 0 || ox >= dst.width || oy >= dst.height) continue;
        const std::uint32_t a = coverage[static_cast<std::size_t>(i)] * base_alpha / 255u;
        if (a != 0) dst.at(ox, oy) = blend_over(dst.at(ox, oy), argb, a);
    }
}

}  // namespace ui
}  // namespace evermore

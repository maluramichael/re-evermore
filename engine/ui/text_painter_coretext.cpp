// Das Gegenstück zu text_painter.cpp (GDI) auf macOS: Systemschrift über CoreText, geglättet in ein 8-Bit-Deckungsbild.
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "gfx/blend.h"
#include "ui/text_painter.h"

namespace evermore::ui {

namespace {

struct CfRelease {
    void operator()(const void* p) const {
        if (p) CFRelease(p);
    }
};
template <class T>
using Cf = std::unique_ptr<std::remove_pointer_t<T>, CfRelease>;

// Die Zeile für den Text (UTF-8) in der Schrift; leer bei Fehler.
Cf<CTLineRef> make_line(CTFontRef font, std::string_view text) {
    const Cf<CFStringRef> str(CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(text.data()),
                                                      static_cast<CFIndex>(text.size()), kCFStringEncodingUTF8, false));
    if (!str) return {};
    // Ohne diesen Schlüssel zeichnet CoreText schwarz statt in der Füllfarbe des Kontexts.
    const void* keys[] = {kCTFontAttributeName, kCTForegroundColorFromContextAttributeName};
    const void* values[] = {font, kCFBooleanTrue};
    const Cf<CFDictionaryRef> attrs(CFDictionaryCreate(nullptr, keys, values, 2, &kCFTypeDictionaryKeyCallBacks,
                                                       &kCFTypeDictionaryValueCallBacks));
    const Cf<CFAttributedStringRef> attributed(CFAttributedStringCreate(nullptr, str.get(), attrs.get()));
    if (!attributed) return {};
    return Cf<CTLineRef>(CTLineCreateWithAttributedString(attributed.get()));
}

}  // namespace

struct TextPainter::Font {
    CTFontRef font;

    Font(int height, Weight weight, const wchar_t*)
        : font(CTFontCreateUIFontForLanguage(weight == Weight::Bold ? kCTFontUIFontEmphasizedSystem : kCTFontUIFontSystem,
                                             static_cast<CGFloat>(height), nullptr)) {}
    ~Font() {
        if (font) CFRelease(font);
    }
    Font(const Font&) = delete;
    Font& operator=(const Font&) = delete;
    Font(Font&&) = delete;
    Font& operator=(Font&&) = delete;
};

TextPainter::TextPainter(int height, Weight weight, const wchar_t* face)
    : font_(std::make_shared<const Font>(height, weight, face)), height_(height) {}

int TextPainter::width(std::string_view text) const {
    if (!font_->font || text.empty()) return 0;
    const Cf<CTLineRef> line = make_line(font_->font, text);
    if (!line) return 0;
    return static_cast<int>(std::ceil(CTLineGetTypographicBounds(line.get(), nullptr, nullptr, nullptr)));
}

void TextPainter::draw(Image& dst, Point at, std::string_view text, std::uint32_t argb) const {
    if (!font_->font || text.empty()) return;
    const int tw = width(text) + 2, th = height_ + height_ / 2;
    if (tw <= 2) return;
    const Cf<CTLineRef> line = make_line(font_->font, text);
    if (!line) return;
    const Cf<CGColorSpaceRef> gray(CGColorSpaceCreateWithName(kCGColorSpaceGenericGray));
    std::vector<std::uint8_t> coverage(static_cast<std::size_t>(tw) * static_cast<std::size_t>(th), 0);
    const Cf<CGContextRef> ctx(CGBitmapContextCreate(coverage.data(), static_cast<std::size_t>(tw),
                                                     static_cast<std::size_t>(th), 8, static_cast<std::size_t>(tw),
                                                     gray.get(), kCGImageAlphaNone));
    if (!ctx) return;
    CGContextSetGrayFillColor(ctx.get(), 1.0, 1.0);
    CGContextSetAllowsAntialiasing(ctx.get(), true);
    CGContextSetShouldSmoothFonts(ctx.get(), false);  // Graustufen, keine Subpixel (die Deckung ist ein Kanal)
    // Grundlinie: wie bei GDI sitzt der Text mit seiner Oberkante oben in der Zelle (links 1 Pixel Rand).
    CGContextSetTextPosition(ctx.get(), 1, static_cast<CGFloat>(th) - CTFontGetAscent(font_->font));
    CTLineDraw(line.get(), ctx.get());
    const std::uint32_t base_alpha = argb >> 24;
    for (int i = 0; i < tw * th; ++i) {
        const int ox = at.x + i % tw, oy = at.y + i / tw;
        if (ox < 0 || oy < 0 || ox >= dst.width || oy >= dst.height) continue;
        const std::uint32_t a = coverage[static_cast<std::size_t>(i)] * base_alpha / 255u;
        if (a != 0) dst.at(ox, oy) = blend_over(dst.at(ox, oy), argb, a);
    }
}

}  // namespace evermore::ui

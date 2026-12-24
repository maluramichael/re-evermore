#include "debug/debug_text.h"
#include "re/string_view.h"

#include <algorithm>
#include <array>

namespace evermore {
namespace debug {
namespace {

constexpr std::uint16_t g(int r0, int r1, int r2, int r3, int r4) {
    return static_cast<std::uint16_t>(r0 << 12 | r1 << 9 | r2 << 6 | r3 << 3 | r4);
}

constexpr char kFirstChar = ' ';
constexpr std::uint16_t kUnknown = g(7, 7, 7, 7, 7);

// ASCII 32 bis 95, Zeile für Zeile (Bit 2 = linkes Pixel).
constexpr std::array<std::uint16_t, 64> kGlyphs = {
    g(0, 0, 0, 0, 0), g(2, 2, 2, 0, 2), g(5, 5, 0, 0, 0), g(5, 7, 5, 7, 5),  //   ! " #
    g(3, 6, 7, 3, 6), g(5, 1, 2, 4, 5), g(2, 5, 2, 5, 3), g(2, 2, 0, 0, 0),  // $ % & '
    g(1, 2, 2, 2, 1), g(4, 2, 2, 2, 4), g(0, 5, 2, 5, 0), g(0, 2, 7, 2, 0),  // ( ) * +
    g(0, 0, 0, 2, 4), g(0, 0, 7, 0, 0), g(0, 0, 0, 0, 2), g(1, 1, 2, 4, 4),  // , - . /
    g(7, 5, 5, 5, 7), g(2, 6, 2, 2, 7), g(7, 1, 7, 4, 7), g(7, 1, 3, 1, 7),  // 0 1 2 3
    g(5, 5, 7, 1, 1), g(7, 4, 7, 1, 7), g(7, 4, 7, 5, 7), g(7, 1, 1, 2, 2),  // 4 5 6 7
    g(7, 5, 7, 5, 7), g(7, 5, 7, 1, 7), g(0, 2, 0, 2, 0), g(0, 2, 0, 2, 4),  // 8 9 : ;
    g(1, 2, 4, 2, 1), g(0, 7, 0, 7, 0), g(4, 2, 1, 2, 4), g(7, 1, 3, 0, 2),  // < = > ?
    g(2, 5, 7, 4, 3), g(2, 5, 7, 5, 5), g(6, 5, 6, 5, 6), g(3, 4, 4, 4, 3),  // @ A B C
    g(6, 5, 5, 5, 6), g(7, 4, 6, 4, 7), g(7, 4, 6, 4, 4), g(3, 4, 5, 5, 3),  // D E F G
    g(5, 5, 7, 5, 5), g(7, 2, 2, 2, 7), g(1, 1, 1, 5, 2), g(5, 5, 6, 5, 5),  // H I J K
    g(4, 4, 4, 4, 7), g(5, 7, 7, 5, 5), g(6, 5, 5, 5, 5), g(2, 5, 5, 5, 2),  // L M N O
    g(6, 5, 6, 4, 4), g(2, 5, 5, 6, 3), g(6, 5, 6, 5, 5), g(3, 4, 2, 1, 6),  // P Q R S
    g(7, 2, 2, 2, 2), g(5, 5, 5, 5, 7), g(5, 5, 5, 5, 2), g(5, 5, 7, 7, 5),  // T U V W
    g(5, 5, 2, 5, 5), g(5, 5, 2, 2, 2), g(7, 1, 2, 4, 7), g(6, 4, 4, 4, 6),  // X Y Z [
    g(4, 4, 2, 1, 1), g(3, 1, 1, 1, 3), g(2, 5, 0, 0, 0), g(0, 0, 0, 0, 7),  // \ ] ^ _
};

}  // namespace

std::uint16_t glyph_bits(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    const int i = c - kFirstChar;
    if (i < 0 || i >= static_cast<int>(kGlyphs.size())) return kUnknown;
    return kGlyphs[static_cast<std::size_t>(i)];
}

int draw_text(Image& img, int x, int y, re::string_view text, std::uint32_t argb, int scale) {
    const int k = scale < 1 ? 1 : scale;
    int cx = x;
    for (const char c : text) {
        const std::uint16_t bits = glyph_bits(c);
        for (int row = 0; row < kGlyphHeight; ++row)
            for (int col = 0; col < kGlyphWidth; ++col) {
                const int shift = (kGlyphHeight - 1 - row) * kGlyphWidth + (kGlyphWidth - 1 - col);
                if (bits >> shift & 1) fill_rect(img, cx + col * k, y + row * k, k, k, argb);
            }
        cx += kCellWidth * k;
    }
    return cx - x;
}

void darken(Image& img, int x, int y, int w, int h) {
    const int x0 = std::max(0, x), y0 = std::max(0, y);
    const int x1 = std::min(img.width, x + w), y1 = std::min(img.height, y + h);
    for (int py = y0; py < y1; ++py)
        for (int px = x0; px < x1; ++px) {
            std::uint32_t& p = img.at(px, py);
            p = 0xFF000000u | (p >> 2 & 0x003F3F3Fu);  // ein Viertel der Helligkeit
        }
}

void fill_rect(Image& img, int x, int y, int w, int h, std::uint32_t argb) {
    const int x0 = std::max(0, x), y0 = std::max(0, y);
    const int x1 = std::min(img.width, x + w), y1 = std::min(img.height, y + h);
    for (int py = y0; py < y1; ++py)
        for (int px = x0; px < x1; ++px) img.at(px, py) = argb;
}

void blit(Image& img, const Image& src, int x, int y) {
    const int x0 = std::max(0, x), y0 = std::max(0, y);
    const int x1 = std::min(img.width, x + src.width), y1 = std::min(img.height, y + src.height);
    for (int py = y0; py < y1; ++py)
        for (int px = x0; px < x1; ++px) img.at(px, py) = src.at(px - x, py - y);
}

}  // namespace debug
}  // namespace evermore

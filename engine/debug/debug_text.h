#pragma once
// Kleine eingebaute Bitmap-Schrift (3x5 Pixel, ASCII 32 bis 95, Kleinbuchstaben als Großbuchstaben) für die
// Entwickler-Einblendung. Gezeichnet wird ins fertige Bild nach dem Renderer, nie in den PpuState: die Einblendung
// gehört nicht zum Spielzustand und taucht in keinem Vergleich mit dem Orakel auf.
#include <cstdint>
#include "re/string_view.h"

#include "gfx/image.h"

namespace evermore {
namespace debug {

constexpr int kGlyphWidth = 3;
constexpr int kGlyphHeight = 5;
constexpr int kCellWidth = kGlyphWidth + 1;  // ein Pixel Abstand
constexpr int kCellHeight = kGlyphHeight + 1;

// Bitmuster eines Zeichens: fünf Zeilen zu drei Bit, Zeile 0 in Bit 14-12, linkes Pixel jeweils im höchsten Bit.
// Unbekannte Zeichen ergeben ein gefülltes Kästchen.
std::uint16_t glyph_bits(char c);

// Text ab (x, y) in Farbe argb, jedes Pixel scale x scale groß (das Menü der Plätze zeichnet doppelt), abgeschnitten
// am Bildrand. Gibt die Breite in Pixeln zurück.
int draw_text(Image& img, int x, int y, re::string_view text, std::uint32_t argb, int scale = 1);

// Rechteck abdunkeln (Hintergrund der Einblendung), abgeschnitten am Bildrand.
void darken(Image& img, int x, int y, int w, int h);
// Rechteck füllen, abgeschnitten am Bildrand.
void fill_rect(Image& img, int x, int y, int w, int h, std::uint32_t argb);
// src mit der oberen linken Ecke bei (x, y) hineinkopieren, abgeschnitten am Bildrand.
void blit(Image& img, const Image& src, int x, int y);

}  // namespace debug
}  // namespace evermore

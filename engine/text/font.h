#pragma once
// Die beiden Textschriften von Secret of Evermore (Europa-ROM), gelesen wie die Schriftwahl $8CA144 es tut.
//
// Der Skriptbefehl für die Schrift nimmt den Offset aus der Tabelle $8C:EAE7 (0x0000, 0x0FA2) und ruft $8CA144:
// Kopf [Höhe][Spalten] in Bank $C4, dann 160 Glyphen zu Höhe * Spalten Bytes (spaltenweise, je Zeile ein Byte,
// 1bpp, Bit 7 links), dann 160 Breitenbytes. Der Zeichner $8CA960 holt Glyphe code - 0x20 (bzw. code - 0x59 ab
// 0xC0) und zeichnet die zweite 8-Pixel-Spalte nur, wenn die Breite größer als 8 ist.
#include <array>
#include <cstdint>
#include <vector>

#include "codec/codecs.h"

namespace evermore {

constexpr std::size_t kFontBank = 0x040000;          // $C4:0000
constexpr std::size_t kFontOffsetTable = 0x0CEAE7;   // $8C:EAE7, zwei Wörter
constexpr int kFontCount = 2;
constexpr int kFontGlyphs = 160;

struct Glyph {
    std::uint8_t width = 0;               // Vorschub in Pixeln (ohne Zeichenabstand des Fensters)
    std::array<std::uint16_t, 16> rows{}; // Bit 15 = linkes Pixel, Höhe Zeilen gültig
};

struct Font {
    int height = 0;    // Zeilen je Glyphe ($0B3D)
    int columns = 0;   // 8-Pixel-Spalten je Glyphe ($0B43)
    std::vector<Glyph> glyphs;
};

// Schrift 0 (Dialog) oder 1 (schmal). Ausnahme bei kaputten Daten.
Font read_font(Bytes rom, int index);
// Glyphenindex eines Zeichencodes wie $8CA960: 0x20-0xBF -> code - 0x20, ab 0xC0 -> code - 0x59; -1 sonst.
int glyph_index(std::uint8_t code);

}  // namespace evermore

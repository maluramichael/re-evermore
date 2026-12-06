#pragma once
// Software-Renderer der SNES-PPU: macht aus einem PpuState (engine/gfx/ppu.h) das Bild, Zeile für Zeile wie die
// Hardware. Maßstab für das Verhalten ist das Bild von Mesen2 (2.1.1), gegengeprüft an fullsnes und am SNESdev-Wiki;
// getestet pixelgenau gegen Mesen-Abzüge (tests/test_gfx_dump.cpp).
//
// Gebaut und an Mesen-Bildern geprüft: Mode 1 (8x8- und 16x16-Kacheln, alle Tilemap-Größen, Scrollen, BG3-Priorität),
// OBJ (alle OBSEL-Größen, Prioritäten, 32 OBJ und 34 Kacheln je Zeile), Farbmathematik mit Haupt- und Nebenbild,
// Helligkeit und Austastung. Gebaut nach Mesens Verhalten, aber noch an keinem Bild des Spiels geprüft: Modes 0, 2,
// 3, 4 (mit Offset pro Kachel), Mode 7 (Matrix, EXTBG, Direktfarbe), Fenster, Mosaik, zeilenweise Änderungen.
// Noch nicht gebaut: Hochauflösung (Mode 5 und 6, Pseudo-Hires über SETINI Bit 3, Ausgabe wäre 512 breit) und
// Zeilensprung (SETINI Bit 0 und 1); solche Zeilen bleiben schwarz.
#include <cstdint>

#include "gfx/image.h"
#include "gfx/ppu.h"

namespace evermore {

// Bildgröße: 256 x 224, mit Overscan (SETINI Bit 2 am Bildanfang) 256 x 239. Zeile 0 ist Scanline 1.
constexpr int kPpuWidth = 256;
constexpr int kPpuHeight = 224;
constexpr int kPpuHeightOverscan = 239;

Image render(const PpuState& state);

// 15-Bit-Farbe (BGR555) wie Mesen nach 0xFFRRGGBB: 5 Bit auf 8 Bit als (v << 3) | (v >> 2).
std::uint32_t ppu_color(std::uint16_t bgr555);

}  // namespace evermore

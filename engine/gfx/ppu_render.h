#pragma once
// Software-Renderer der SNES-PPU: macht aus einem PpuState (engine/gfx/ppu.h) das Bild, Zeile für Zeile wie die
// Hardware. Maßstab für das Verhalten ist das Bild von Mesen2 (2.1.1), gegengeprüft an fullsnes und am SNESdev-Wiki;
// getestet pixelgenau gegen Mesen-Abzüge (tests/test_gfx_dump.cpp).
//
// An Spielbildern aus Mesen geprüft (Demo und Slice-Orakel): Mode 1 (8x8- und 16x16-Kacheln, Scrollen,
// BG3-Priorität), OBJ, Farbmathematik mit Haupt- und Nebenbild, Helligkeit und Austastung. An Mesen mit gesetzten
// Registern geprüft, nicht an Spielbildern: Modes 0, 2, 3, 4 (Offset pro Kachel, Direktfarbe), Mode 7 (Matrix,
// Spiegeln, Rand, EXTBG), Fenster mit allen Logiken, Clip/Verhindern, feste Farbe, Mosaik, alle OBSEL-Größen,
// Tilemap-Größen, Overscan, OBJ-Prioritätsdrehung. Nur synthetisch geprüft: zeilenweise Änderungen (lines).
// Noch nicht gebaut: Hochauflösung (Mode 5 und 6, Pseudo-Hires über SETINI Bit 3, Ausgabe wäre 512 breit) und
// Zeilensprung (SETINI Bit 0 und 1); solche Zeilen bleiben schwarz.
#include <cstdint>

#include "gfx/image.h"
#include "gfx/ppu.h"

namespace evermore {

// Bild in kSnesWidth x kSnesHeight (gfx/ppu.h), mit Overscan (SETINI Bit 2 am Bildanfang) kSnesHeightOverscan Zeilen.
// Zeile 0 ist Scanline 1. Farben über bgr555_to_argb (core/color.h).
// hidden_layers: Ebenen, die der Renderer auslässt, Bits wie TM ($212C: Bit 0-3 BG1-BG4, Bit 4 OBJ), auf Haupt- und
// Nebenbild. Nur für die Fehlersuche (Entwicklertasten F2-F4, F6); der PpuState bleibt dabei unverändert.
// mode7_shift: die Spalten mode7_shift bis mode7_shift + 255 der Mode-7-Ebene statt 0 bis 255 (Breitbild im Flug).
Image render(const PpuState& state, std::uint8_t hidden_layers = 0, int mode7_shift = 0);

}  // namespace evermore

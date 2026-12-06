#pragma once
// Baut aus einer extrahierten Karte (world/room) den Bildzustand der PPU, wie ihn das Spiel auf Karten einrichtet:
// Mode 1, BG1 (vordere Ebene) und BG2 (Boden) mit 16x16-Kacheln, Zeichen ab VRAM-Byte $4000 (BG12NBA = $22),
// Tilemaps ab Wort $0000 (BG1) und $0400 (BG2), je 32x32 Kacheln, die Karte rollt darin um. CGRAM-Zeilen 0 bis 7 aus
// den Palettenfamilien. Figuren, HUD (BG3) und Animationen fehlen noch; dafür sorgen später die Szenen.
// Geprüft gegen Mesen-Abzüge der Demo (tests/test_gfx_dump.cpp, gfx_room_state_matches_mesen).
#include "gfx/image.h"
#include "gfx/ppu.h"
#include "world/room.h"

namespace evermore {

// Bildzustand mit der Karte so gerollt, dass Kartenpixel (x, y) oben links im Bild steht.
PpuState room_view_state(const Room& room, int x, int y);

// Ganze Karte über die PPU gezeichnet: Ausschnitte zu 256x224 aneinandergesetzt (für -shot).
Image draw_room_ppu(const Room& room);

}  // namespace evermore

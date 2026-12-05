#pragma once
// Zeichnet eine Karte aus ihren extrahierten Daten (Software, Mode 1 mit 16x16-Kacheln): erst BG2 (Boden), dann
// BG1 (vordere Ebene), Farbe 0 durchsichtig. Prioritätsbit und Figuren folgen mit M2/M3.
#include "gfx/image.h"
#include "world/room.h"

namespace evermore {

// Ganze Karte, width*16 x height*16 Pixel.
Image draw_room(const Room& room);

// Ausschnitt ab Pixel (x, y) in der Größe w x h; außerhalb der Karte schwarz.
Image draw_room_view(const Room& room, int x, int y, int w, int h);

}  // namespace evermore

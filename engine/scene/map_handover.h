#pragma once
#include "gfx/ppu.h"
#include "scene/field.h"
#include "scene/map_snes.h"
#include "scene/text_screen.h"

namespace evermore {

// Was eine Szene mit Karte der nächsten außer dem Spielzustand hinterlässt: die Karte, wie sie steht, die SNES-Ausgabe
// samt ihren Resten und Warteschlangen, die Textanzeige und das zuletzt gezeigte Bild. Das Original räumt beim
// Szenenwechsel nichts auf (ein im letzten Durchlauf geschlossenes Fenster ist erst nach dem nächsten NMI weg).
struct MapHandover {
    Field field;
    MapSnes out;
    TextScreen text;
    PpuState shown;
};

}  // namespace evermore

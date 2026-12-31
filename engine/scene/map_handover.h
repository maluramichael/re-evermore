#pragma once
#include <cstdint>
#include <vector>

#include "gfx/ppu.h"
#include "scene/field.h"
#include "scene/map_snes.h"
#include "scene/text_screen.h"
#include "world/room.h"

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

// The collision grid of the map before, until the first map of a scene is loaded: a new game puts boy and dog on it.
struct GridBefore {
    std::vector<std::uint16_t> cells;
    std::vector<Stamp> stamps;
    int width = 0, height = 0, base = 0;
};

}  // namespace evermore

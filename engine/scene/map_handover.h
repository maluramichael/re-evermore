#pragma once
#include <cstdint>
#include <vector>

#include "gfx/ppu.h"
#include "scene/field.h"
#include "scene/map_snes.h"
#include "scene/text_screen.h"
#include "world/room.h"

namespace evermore {

// In addition to game state, a map scene passes on the current map, SNES output with leftovers and queues,
// text rendering, and the last picture shown. The original leaves these intact across scene changes. A
// window closed in the last pass disappears only after the next NMI.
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

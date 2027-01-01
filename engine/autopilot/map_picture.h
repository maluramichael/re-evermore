#pragma once
// Picture of the walkable area of the running map for the routes: every pixel a piece of kMapScale map pixels,
// free white, blocked dark, a fine grid every 64 and a bold one every 256 map pixels (to read off the coordinates
// for goto and point), cells with step triggers (exits, scenes) orange, with button triggers violet, the player
// green, the other figures red.
#include <vector>
#include "core/span.h"

#include "gfx/image.h"
#include "scene/script_map.h"
#include "world/movement.h"

namespace evermore::autopilot {

constexpr int kMapScale = 2;

// A trigger of the map as a rectangle in map pixels (x0 <= x < x1, y0 <= y < y1), in the order of the list.
struct TriggerArea {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
// Step triggers: exits, scenes. Button triggers: huts, chests, conversations.
enum class TriggerKind : std::uint8_t { Step, Button };
std::vector<TriggerArea> map_triggers(const ScriptMap& map, evermore::span<const std::uint8_t> rom, TriggerKind kind);

Image map_picture(const ScriptMap& map, const MovementTables& tables, evermore::span<const std::uint8_t> rom);

}  // namespace evermore::autopilot

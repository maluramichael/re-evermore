#pragma once
// Bild der begehbaren Fläche der laufenden Karte für die Routen: jedes Pixel ein Stück von kMapScale Kartenpixeln,
// frei weiß, gesperrt dunkel, ein feines Gitter alle 64 und ein kräftiges alle 256 Kartenpixel (zum Ablesen der
// Koordinaten für goto und point), Zellen mit Trittauslösern (Ausgänge, Szenen) orange, mit Knopfauslösern violett,
// der Spieler grün, die anderen Figuren rot.
#include <vector>
#include "core/span.h"

#include "gfx/image.h"
#include "scene/script_map.h"
#include "world/movement.h"

namespace evermore {
namespace autopilot {

constexpr int kMapScale = 2;

// Ein Auslöser der Karte als Rechteck in Kartenpixeln (x0 <= x < x1, y0 <= y < y1), in der Reihenfolge der Liste.
struct TriggerArea {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
// Trittauslöser: Ausgänge, Szenen. Knopfauslöser: Hütten, Truhen, Gespräche.
enum class TriggerKind : std::uint8_t { Step, Button };
std::vector<TriggerArea> map_triggers(const ScriptMap& map, evermore::span<const std::uint8_t> rom, TriggerKind kind);

Image map_picture(const ScriptMap& map, const MovementTables& tables, evermore::span<const std::uint8_t> rom);

}  // namespace autopilot
}  // namespace evermore

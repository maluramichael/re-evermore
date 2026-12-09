#pragma once
// Bild der begehbaren Fläche der laufenden Karte für die Routen: jedes Pixel ein Stück von kMapScale Kartenpixeln,
// frei weiß, gesperrt dunkel, ein feines Gitter alle 64 und ein kräftiges alle 256 Kartenpixel (zum Ablesen der
// Koordinaten für goto und point), Zellen mit Trittauslösern (Ausgänge, Szenen) orange, mit Knopfauslösern violett,
// der Spieler grün, die anderen Figuren rot.
#include <span>

#include "gfx/image.h"
#include "scene/script_map.h"
#include "world/movement.h"

namespace evermore::autopilot {

constexpr int kMapScale = 2;

Image map_picture(const ScriptMap& map, const MovementTables& tables, std::span<const std::uint8_t> rom);

}  // namespace evermore::autopilot

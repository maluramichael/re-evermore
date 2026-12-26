#pragma once
// Befehle der Skript-VM, die jede Szene gleich braucht: Variablen, Blenden, Helligkeit, Ebenen, Ton, Kartenobjekte,
// Unterskripte aus der Tabelle, Textfenster und Kartenwechsel. Was außerhalb des VM-Speichers wirkt, geht an den
// ScriptHost der Szene. Figurenbefehle stehen in scene/actors.h. Herleitung mit Adressen:
// secret-of-evermore-re/docs/scripts.md, "Interpreter".
#include "script/host.h"
#include "script/vm.h"

namespace evermore::script {

// host muss länger leben als die VM-Handler.
void install_common_ops(Vm& vm, ScriptHost& host);

// CHANGE_MAP ($8CDF5A) to a map and a place in pixels.
struct MapTarget {
    int map;
    std::uint16_t x, y;
};
void change_to_map(Vm& vm, ScriptHost& host, MapTarget to);

// Eine Farbe c der Farbblende $97 (ScriptHost::ColorFade): Mischung wie $90D36F, Zuschläge mit den Grenzen von
// $8CE92B. Für jede Szene, die $97 umsetzt.
std::uint16_t fade_color(std::uint16_t c, const ScriptHost::ColorFade& f);

}  // namespace evermore::script

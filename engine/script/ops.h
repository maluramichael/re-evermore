#pragma once
// Befehle der Skript-VM, die jede Szene gleich braucht: Variablen, Blenden, Helligkeit, Ebenen, Ton, Kartenobjekte,
// Subscripts from the table, text windows, and map transitions. Effects outside VM memory go to the
// ScriptHost der Szene. Figurenbefehle stehen in scene/actors.h. Herleitung mit Adressen:
// secret-of-evermore-re/docs/scripts.md, "Interpreter".
#include "script/host.h"
#include "script/vm.h"

namespace evermore::script {

// host must outlive the VM handlers.
void install_common_ops(Vm& vm, ScriptHost& host);

// CHANGE_MAP ($8CDF5A) to a map and a place in pixels.
struct MapTarget {
    int map;
    std::uint16_t x, y;
};
void change_to_map(Vm& vm, ScriptHost& host, MapTarget to);

// A color c in color fade $97 (ScriptHost::ColorFade): blend as in $90D36F, additions clamped as in
// $8CE92B. Used by each scene that implements $97.
std::uint16_t fade_color(std::uint16_t c, const ScriptHost::ColorFade& f);

}  // namespace evermore::script

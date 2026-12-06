#pragma once
// Befehle der Skript-VM, die jede Szene gleich braucht: Variablen, Blenden, Helligkeit, Ebenen, Ton, Kartenobjekte,
// Unterskripte aus der Tabelle, Textfenster und Kartenwechsel. Was außerhalb des VM-Speichers wirkt, geht an den
// ScriptHost der Szene. Figurenbefehle stehen in script/figures.h. Herleitung mit Adressen:
// secret-of-evermore-re/docs/scripts.md, "Interpreter".
#include "script/host.h"
#include "script/vm.h"

namespace evermore::script {

// host muss länger leben als die VM-Handler.
void install_common_ops(Vm& vm, ScriptHost& host);

}  // namespace evermore::script

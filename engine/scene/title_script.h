#pragma once
// Befehle des Startskripts von Karte 97 (Titelszene, $93:E48C), die außerhalb der Skript-VM wirken: Blende, Kamera
// auf das Ziel setzen, Musik, Figuren. Sie arbeiten nur auf dem Spielzustand im Speicher der VM.
//
// Figurenbefehle ($2A, $43, $78, $97, $9B, $B5, $BA, $C0) brauchen die Figuren-Engine (engine/sprite). Bis dahin
// lesen sie ihre Operanden wie das Original, damit Ablauf und Zufallsfolge stimmen, und tun sonst nichts.
#include "scene/field.h"
#include "script/vm.h"

namespace evermore {

// field: Kartenobjekte für $5C und WAIT_DEST; ohne Karte liest $5C nur seine Operanden.
void install_title_ops(script::Vm& vm, Field* field);

}  // namespace evermore

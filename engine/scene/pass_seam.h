#pragma once
// Prüfnähte der Hauptschleife für den Vergleich mit dem Orakel; das Spiel setzt sie nie.
#include <cstdint>
#include <functional>
#include "core/span.h"

#include "script/vm.h"

namespace evermore {

// Prüfnaht vor den Figuren jedes Durchlaufs: das Original dreht den Zufall in der Leerlaufschleife weiter, so oft die
// Rechenzeit reicht; Wege, Hund und Gegner hängen daran.
using PassSeam = std::function<void(script::Vm&)>;
// Prüfnaht der Wegsuche in der Leerlaufschleife (FieldActors::idle_search).
using SearchSeam = std::function<bool(span<const std::uint8_t> wram, int done)>;

}  // namespace evermore

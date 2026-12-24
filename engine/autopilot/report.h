#pragma once
// Wo der Autopilot steht, wenn er nicht weiterkommt (HANDBUCH.md Abschnitt 30): Szene, Spielerfigur, Figuren,
// laufende Skripte, Knopf- und Trittauslöser der Karte und das Inventar, als Text.
#include <string>

#include "game/flow.h"

namespace evermore {
namespace autopilot {

std::string describe(const game::Flow& flow);
// ", KP Junge 30, Hund 30" auf dem Feld, sonst leer (Zeile je Abschnitt).
std::string party_hp(const game::Flow& flow);

}  // namespace autopilot
}  // namespace evermore

#pragma once
// Where the autopilot stands when it cannot go on (HANDBUCH.md section 30): scene, player figure, figures, running
// scripts, button and step triggers of the map and the inventory, as text.
#include <string>

#include "game/flow.h"

namespace evermore::autopilot {

std::string describe(const game::Flow& flow);
// ", KP Junge 30, Hund 30" on the field, otherwise empty (line per section).
std::string party_hp(const game::Flow& flow);

}  // namespace evermore::autopilot

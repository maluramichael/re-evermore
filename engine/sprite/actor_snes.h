#pragma once
// SNES output for actors: turns the actors of a frame (sprite/actor) into commands for sprite_compose in the
// Reihenfolge des Originals (Anzeigeliste $8FC5B3 -> $8FC708 -> $8FC662 -> $809609, Abarbeitung $8096BA). Hier
// The commands contain OAM attributes, chunk flag masks, and sort keys; an output without SNES limits sorts and
// colors actors itself.
#include <vector>
#include "core/span.h"

#include "sprite/actor.h"
#include "sprite/sprite_snes.h"

namespace evermore {

// Higher key first (lower in the image is in front); for equal keys, the later inserted level is in front.
// Geschosse kommen nach den Figuren in dieselbe Liste ($90DBC1).
std::vector<SpriteDraw> actor_draws(evermore::span<const Actor> actors, const ActorView& view,
                                    evermore::span<const ShotSprite> shots = {});

}  // namespace evermore

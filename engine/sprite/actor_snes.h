#pragma once
// SNES-Ausgabe der Figuren: macht aus den Figuren eines Bildes (sprite/actor) die Aufträge an sprite_compose in der
// Reihenfolge des Originals (Anzeigeliste $8FC5B3 -> $8FC708 -> $8FC662 -> $809609, Abarbeitung $8096BA). Hier
// entstehen OAM-Attribut, Maske der Stückflags und Sortierschlüssel; eine Ausgabe ohne SNES-Grenzen sortiert und
// färbt die Figuren selbst.
#include <vector>
#include "core/span.h"

#include "sprite/actor.h"
#include "sprite/sprite_snes.h"

namespace evermore {

// Höherer Schlüssel zuerst (weiter unten im Bild liegt vorn); bei gleichem Schlüssel die später eingefügte Ebene.
// Geschosse kommen nach den Figuren in dieselbe Liste ($90DBC1).
std::vector<SpriteDraw> actor_draws(evermore::span<const Actor> actors, const ActorView& view,
                                    evermore::span<const ShotSprite> shots = {});

}  // namespace evermore

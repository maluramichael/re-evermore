#pragma once
// Kommando an den Soundtreiber, wie das Spiel es über $8C84F1 schickt: Bild F (wie im Port-Mitschnitt des Orakels),
// Kommando (Port 3), Parameter (Port 0 und 1). Szenen sammeln sie in Reihenfolge, der Ablauf gibt sie an den Ton
// (game::Scene::sounds). Lieder laufen über Scene::song: Hochladen ($0E), $02 und Start $06 schickt engine/audio.
#include <cstdint>

namespace evermore {

struct SoundCommand {
    int frame = 0;
    std::uint8_t cmd = 0, p0 = 0, p1 = 0;
    bool operator==(const SoundCommand&) const = default;
};

}  // namespace evermore

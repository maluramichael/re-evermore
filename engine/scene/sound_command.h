#pragma once
// Kommando an den Soundtreiber, wie das Spiel es über $8C84F1 schickt: Bild F (wie im Port-Mitschnitt des Orakels),
// Kommando (Port 3), Parameter (Port 0 und 1). Szenen sammeln sie in Reihenfolge, der Ablauf gibt sie an den Ton
// (game::Scene::sounds). Lieder laufen über Scene::song: Hochladen ($0E), $02 und Start $06 schickt engine/audio.
#include <cstdint>

namespace evermore {

// Kommandos (Port 3) aus secret-of-evermore-re docs/audio.md, "Command protocol".
constexpr std::uint8_t kSoundSfx = 0x04;        // Klang
constexpr std::uint8_t kSoundPanning = 0x16;    // feste Stereolage
constexpr std::uint8_t kSoundKeyOffAll = 0x1A;  // alle Stimmen aus
constexpr std::uint8_t kSoundKeyOff = 0x1C;     // Stimmen aus nach Parameter
constexpr std::uint8_t kSoundVolume = 0x28;     // Musiklautstärke
constexpr std::uint8_t kSoundTempo = 0x2A;
constexpr std::uint8_t kSoundNoop = 0x2C;
constexpr std::uint8_t kSoundSfxParams = 0x30;  // Klangparameter

struct SoundCommand {
    int frame = 0;
    std::uint8_t cmd = 0, p0 = 0, p1 = 0;
    // Song the scene wanted when it sent this command, 0: not said. It tells whether the command belongs before or
    // after a change of song in the same frame; not part of the comparison with the oracle.
    int song = 0;
    bool operator==(const SoundCommand& o) const {
        return frame == o.frame && cmd == o.cmd && p0 == o.p0 && p1 == o.p1;
    }
    bool operator!=(const SoundCommand& o) const { return !(*this == o); }
};

}  // namespace evermore

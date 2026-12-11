#pragma once
// SNES-Ausgabe des Game Over (Zustand: scene/game_over): die Farben, die $8EE1A8-$8EE3A2 je Schritt rechnen. Quelle ist
// die Kopie des Palettenpuffers $7E6187 beim Beginn ($7FB400), nicht das Bild: in OBJ-Zeilen ohne Figur steht dort
// mehr als im CGRAM. Gemischt wird zurück in den Puffer, deshalb drehen die Farbzyklen der Karte die gedimmten Farben.
#include <array>
#include <cstdint>
#include "core/span.h"

#include "core/bytes.h"
#include "scene/actors.h"
#include "scene/field.h"
#include "scene/field_snes.h"

namespace evermore {

// $90D36F gegen Schwarz: je Kanal (c * light) >> 8, light 0 bis 256.
std::uint16_t dim_color(std::uint16_t color, int light);

class GameOverSnes {
public:
    // Puffer beim Beginn: Karte (field.palette) und die OBJ-Farben im WRAM. hud: die HUD-Farben der ROM ($C4:3EA4).
    GameOverSnes(const Field& field, Bytes wram, const HudAssets& hud);
    // Farben 16-223 (Karte und die OBJ-Zeilen 0-5). Wie $90D36F landet das Ergebnis im Puffer (field.palette, wram).
    void scene(int light, Field& field, ActorEngine& actors, evermore::span<std::uint8_t> wram) const;
    // Junge, Hund (OBJ-Zeilen 6 und 7) und das HUD; hud_out sind die Farben 8-15 des Bilds. Wie $8EE39E gehen die
    // übrigen OBJ-Farben mit, jetzt schwarz.
    void party(int light, ActorEngine& actors, evermore::span<std::uint8_t> wram,
               std::array<std::uint16_t, 8>& hud_out) const;

private:
    std::array<std::uint16_t, 256> saved_{};
    std::array<std::uint16_t, 8> hud_;
};

}  // namespace evermore

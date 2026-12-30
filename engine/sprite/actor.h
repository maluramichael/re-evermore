#pragma once
// Figuren als Zustand mit Bedeutung: Lage auf der Karte, Höhe, Ebene, aktuelles Bild (zwei Metasprite-Ebenen),
// Sichtbarkeit, Priorität gegen den Hintergrund, Palette und Spiegelung. Daraus macht sprite/actor_snes die
// Zeichenaufträge der SNES-Ausgabe (OAM-Attribut, Maske, Sortierschlüssel); hier steht nichts davon.
//
// actors_from_wram() liest die Figuren aus einem WRAM-Abzug (Figurenkette $3DDF), solange Skripte und Bewegung
// fehlen; die Umrechnung der Figurenfelder in Bedeutung folgt $8FC708 (Adressen in actor.cpp).
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "sprite/segments.h"

namespace evermore {

constexpr std::uint16_t kDrawSegments = 4;

struct Actor {
    std::uint16_t x = 0, y = 0;  // Kartenpixel
    std::int16_t height = 0;     // über dem Boden: Körper height/16 Pixel höher; negativ: kein Körper
    std::uint8_t level = 0;      // Ebene 0 bis 3: Bezug für Sortierung und Kamera
    std::uint32_t feet = 0;      // Metasprite der unteren Ebene (Schatten, Füße), 24-Bit-Zeiger, 0 = keins
    std::uint32_t body = 0;      // Metasprite der oberen Ebene
    bool hide_feet = false, hide_body = false;
    bool visible = true;
    std::uint8_t priority = 2;  // gegen den Hintergrund, 2 oder 3
    bool own_priority = false;  // die Stücke des Metasprites dürfen ihre Priorität selbst setzen
    bool chunk_palette = true;  // keine eigene Palette: die Stücke bringen ihre mit
    std::uint8_t palette = 0;   // OBJ-Palette 0 bis 7
    bool flip_x = false, flip_y = false;
    std::uint16_t other_attributes = 0;    // übrige Bits des Attributworts der Figur, unverändert weitergereicht
    std::uint16_t draw_kind = 0;           // 0: its own picture, 2: only its place, kDrawSegments: its segments
    std::vector<segments::Segment> parts;  // its segments, from the head on
};

// Bezug: Kamera, Scrollart des Raums (bei 2 folgen Figuren der Ebene 0 der BG1-Lage) und die Höhe, ab der der
// Körper vor allem steht.
struct ActorView {
    std::uint16_t cam_x = 0, cam_y = 0;
    std::uint16_t scroll_mode = 0;
    std::uint16_t bg1_x = 0, bg1_y = 0;
    std::uint16_t high_threshold = 0;
};

// Geschoss als Bild: Standpunkt am Boden (er bestimmt die Sortierung), die um die Abschusshöhe angehobene Zeile,
// Ebene, Metasprite und Attributwort (Palette, Spiegelung).
struct ShotSprite {
    std::uint16_t x = 0, y = 0;  // Kartenpixel
    std::uint16_t shown_y = 0;
    std::uint8_t level = 0;  // Ebene 0 bis 3
    std::uint32_t sprite = 0;
    std::uint16_t attributes = 0;
};

// Figur aus einem Figurenblock ab Versatz at (WRAM-Abzug oder einzelner Block); prio_flag ist $7E23C1. Wirft, wenn
// der Block nicht ganz in mem liegt (Einstieg aus einem Abzug).
Actor actor_from_bytes(evermore::span<const std::uint8_t> mem, std::size_t at, std::uint16_t prio_flag);
// The same for the figure at address at of a whole WRAM image, with its segments.
Actor actor_in_wram(evermore::span<const std::uint8_t> wram, std::size_t at, std::uint16_t prio_flag);
// Figurenkette und Bezug aus einem WRAM-Abzug (128 KB, $7E0000 bei 0); wirft bei zu kurzem Abzug oder einer Kette
// über 256 Figuren.
std::vector<Actor> actors_from_wram(evermore::span<const std::uint8_t> wram);
// Ohne zu werfen: true, wenn wram ein ganzer Abzug ist und die Figurenkette höchstens 256 Figuren hat, die ganz im
// WRAM liegen. Für Übergaben im Spieltakt, bevor sie wie ein Abzug gelesen werden.
bool actor_chain_valid(evermore::span<const std::uint8_t> wram);
ActorView actor_view_from_wram(evermore::span<const std::uint8_t> wram);

}  // namespace evermore

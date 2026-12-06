#pragma once
// Figuren als Zustand mit Bedeutung: Lage auf der Karte, Höhe, Ebene, aktuelles Bild (zwei Metasprite-Ebenen),
// Palette und Priorität. display_list() macht daraus die Zeichenaufträge eines Bildes in der Reihenfolge des
// Originals (Anzeigeliste $CFC5B3 -> $8FC708 -> $CFC662 -> $809609, Abarbeitung $8096BA); was dabei nur der
// SNES-Ausgabe dient (OAM-Attribut, Maske, Sortierschlüssel), entsteht erst dort.
//
// Die Felder entsprechen dem Figurenblock im WRAM (Versatz im Kommentar, secret-of-evermore-re docs/sprites.md);
// actors_from_wram() liest sie aus einem Abzug, solange Skripte und Bewegung fehlen.
#include <cstdint>
#include <span>
#include <vector>

#include "sprite/sprite_snes.h"

namespace evermore {

struct Actor {
    std::uint16_t x = 0, y = 0;  // Kartenpixel (+$1A, +$1C)
    std::uint16_t height = 0;    // Höhe über dem Boden (+$1E): Körper height/16 Pixel höher, negativ: kein Körper
    std::uint16_t level = 0;     // Ebene (+$18 Bits 4-5): Bezug für Sortierung und Priorität
    std::uint32_t feet = 0;      // Metasprite der unteren Ebene (+$09, Schatten, Füße), 24 Bit
    std::uint32_t body = 0;      // Metasprite der oberen Ebene (+$06), 24 Bit
    bool hide_feet = false;      // +$12 Bit 14
    bool hide_body = false;      // +$12 Bit 15
    std::uint16_t palette = 0;   // +$0C: OAM-Attribut (Bits 1-3 Palette), High-Byte erweitert die Maske; 0 = Maske $CE
    std::uint16_t state = 0;     // +$10 (Bit 10: Priorität 3, solange $23C1 gesetzt)
    std::uint16_t visibility = 0;  // +$3C: Bits 8-11 Sichtbarkeit ($8 = unsichtbar), 4-5 Ebene, 12 Priorität 3
    std::uint16_t draw_kind = 0;   // +$82: 0 normal, 2 nur Lage, 4 eigene Zeichenroutine $8FC801 (fehlt)
};

// Bezug der Bildschirmlage: Kamera ($59/$5B), Scrollart des Raums ($7E241F; bei 2 folgen Figuren der Ebene 0 der
// BG1-Lage $010E/$0110), $23C1 und die Höhe $23C5, ab der der Körper Priorität 3 bekommt.
struct ActorView {
    std::uint16_t cam_x = 0, cam_y = 0;
    std::uint16_t scroll_mode = 0;
    std::uint16_t bg1_x = 0, bg1_y = 0;
    std::uint16_t prio_flag = 0;
    std::uint16_t high_threshold = 0;
};

// Zeichenaufträge der Figuren in Listenreihenfolge (actors wie die Figurenkette $3DDF). Höherer Schlüssel zuerst,
// also weiter unten im Bild vorn; bei gleichem Schlüssel die später eingefügte Ebene zuerst.
std::vector<SpriteDraw> display_list(std::span<const Actor> actors, const ActorView& view);

// Figur aus einem Figurenblock ab Versatz at (WRAM-Abzug oder einzelner Block).
Actor actor_from_bytes(std::span<const std::uint8_t> mem, std::size_t at);
// Figurenkette und Bezug aus einem WRAM-Abzug (128 KB, $7E0000 bei 0).
std::vector<Actor> actors_from_wram(std::span<const std::uint8_t> wram);
ActorView actor_view_from_wram(std::span<const std::uint8_t> wram);

}  // namespace evermore

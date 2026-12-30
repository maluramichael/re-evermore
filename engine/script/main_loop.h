#pragma once
// Teile eines Durchlaufs der Hauptschleife ($8EE417), die auf den Skriptvariablen arbeiten. Sie lesen und
// schreiben nur Spielzustand im Speicher der VM, kein VRAM und keine Register.
#include <cstdint>
#include "core/span.h"

#include "script/vm.h"

namespace evermore::script {

// Zähler der Durchläufe $0B19 (32 Bit) eins weiter ($8EE417), im WRAM-Abbild einer Szene mit oder ohne Skript-VM
// (Vm::count_tick, Kartenszene).
void count_pass(evermore::span<std::uint8_t> memory);

// Kamera ($909E98): fährt mit $242F/16 Pixel je Durchlauf auf ($242B, $242D) zu, Bruchteile sammelt $0F3A; der
// sichtbare Ausschnitt $59/$5B ist Kamera plus Beben, begrenzt auf 0 bis $08F6/$08F8. Ist $242B negativ, folgt
// die Kamera im Original der Figur ($909EB5); das ist noch nicht nachgebaut, die Kamera bleibt dann stehen.
void move_camera(Vm& vm);

// Beben ($9098AA, vor der Kamera): solange $C3 steht, je Durchlauf ein Zufallszug; Versatz $C5 aus dem unteren Byte
// des Ergebnisses, $C7 aus dem oberen Byte von $0133 danach, je im Bereich -a bis a ($2409, $240B). carry: Übertrag
// in den Zufall (im Original der Stand nach $90A6F4).
void shake_camera(Vm& vm, bool carry = false);

// Kartengrenzen in Pixeln ($23E9-$23EF), vom Kartenlader gesetzt, dazu der größte Ausschnitt $08F6/$08F8.
struct MapBounds {
    std::uint16_t left = 0, top = 0, right = 0, bottom = 0;
};
void set_map_bounds(Vm& vm, const MapBounds& b);

// $9094B0: Kamera und Ausschnitt springen auf das Ziel ($242B/$242D), begrenzt auf die Karte.
void place_camera(Vm& vm);

// Blende ($8EE5AE): solange Bit 15 von $0B83 steht und das Bild nicht abgeschaltet ist, geht die Helligkeit
// $0106 je Durchlauf eine Stufe auf das Ziel im unteren Byte zu (höchstens $0B8B).
void step_fade(Vm& vm);

// Anfang eines Durchlaufs ($8EE3FB): ist Flag $493 gesetzt und Start neu gedrückt ($0104 Bit 12), setzt das Spiel
// Flag $495. Die Titelszene setzt $493 gleich zu Beginn und fragt $495 in ihren Schleifen ab.
void poll_start(Vm& vm, bool start_pressed);

// Die Kartenschleife endet nach einem Durchlauf, in dem die Flags $493, $494 und $495 stehen ($8EE518).
bool title_exit_flags(const Vm& vm);

// Flag $49A, the demo: the title script sets it when nobody pressed START ($93:E753), the enter script of map 49 and
// those of the demo's maps branch on it ($93:E812).
inline constexpr std::uint16_t kDemoFlag = 0x49A;
bool demo_running(const Vm& vm);

// Grundwerte beim Einschalten, soweit Skripte sie lesen:
// - Flag $492 = kein gültiger Spielstand im SRAM ($808B76 nach der Prüfung $8DC663). Die Titelszene führt damit
//   von "Press START" direkt zur Namenseingabe statt ins Ladmenü.
// - Variable $2DD ($2535) = 1 ($808D15). Die Titelszene fragt Bit 0 und 1 ab ($93:E455), Bedeutung noch offen.
void init_game_variables(Vm& vm, bool save_present);

// Neues Spiel nach der Namenseingabe ($808CC1): Variablen $2258-$2558 leer bis auf die Flags $22E9 Bit 5, $22EA
// Bit 2 (kein Spielstand) und $22EB Bits 1 und 2, Slotliste leer, $2535 = 1. Fenster setzt
// script::reset_text_windows zurück, Figuren ActorEngine::reset_new (scene/actors.h).
void new_game(Vm& vm);

// Beim Betreten einer Karte ($808D81): Variablen $2834-$28FB leer (Mitschnitt: Bild 2647, PC $808DAF).
void clear_map_variables(Vm& vm);

}  // namespace evermore::script

#pragma once
// Teile eines Durchlaufs der Hauptschleife ($8EE417), die auf den Skriptvariablen arbeiten. Sie lesen und
// schreiben nur Spielzustand im Speicher der VM, kein VRAM und keine Register.
#include "script/vm.h"

namespace evermore::script {

// Kamera ($909E98): fährt mit $242F/16 Pixel je Durchlauf auf ($242B, $242D) zu, Bruchteile sammelt $0F3A; der
// sichtbare Ausschnitt $59/$5B ist Kamera plus Beben, begrenzt auf 0 bis $08F6/$08F8. Ist $242B negativ, folgt
// die Kamera im Original der Figur ($909EB5); das ist noch nicht nachgebaut, die Kamera bleibt dann stehen.
void move_camera(Vm& vm);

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

// Spielstand-Grundwerte ($808CC1), soweit Skripte sie lesen: Variable $2DD ($2535) = 1. Die Titelszene fragt
// Bit 0 und 1 davon ab ($93:E455); die Bedeutung ist noch offen.
void init_game_variables(Vm& vm);

}  // namespace evermore::script

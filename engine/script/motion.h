#pragma once
// Bewegungs-Engine der Figuren (Bank $8F), soweit Skriptbefehle sie anstoßen: Steuerblöcke ab $7E3BC9 (Index X,
// Freiliste $3BC7), je Figur +$6A und +$6C (Steuerblock oder $FFFF) und +$98 (Folge-Block von Junge und Hund). Die
// Routinen arbeiten wie das Original direkt auf dem Speicher der VM; die Namen der Felder stehen, soweit ihre
// Bedeutung verfolgt ist, in docs/scripts.md (secret-of-evermore-re).
#include <cstdint>

#include "script/vm.h"

namespace evermore::script {

// $8F98C7: Steuerblock x zurück in die Freiliste ($3C14 = 0, Verkettung über $3BC9).
void free_motion_block(Vm& vm, std::uint16_t x);
// $8F98AF: Steuerblock aus +$6A der Figur freigeben, +$6A = $FFFF.
void release_control(Vm& vm, std::uint16_t fig);
// $8FA893: laufende Bewegung (+$6C) beenden: wartet ein Skript darauf ($3C1A), bekommt dessen Slot die Bits in +$09
// ($8CD3D9); Block frei, +$6C = $FFFF, +$14 Bit 11 aus.
void stop_motion(Vm& vm, std::uint16_t fig);
// $8F98E8 mit $8FA6D4: Folge-Block x von Junge oder Hund auf die Lage der Figur zurücksetzen.
void reset_follow(Vm& vm, std::uint16_t fig, std::uint16_t x);

// $2A, $2B, $C0 (Figuren anhalten bzw. freigeben). Die Gesichter $74-$77 setzen +$22.
void install_motion_ops(Vm& vm);

}  // namespace evermore::script

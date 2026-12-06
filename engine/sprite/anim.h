#pragma once
// Animations-VM der Figuren (Verteiler $9080D2, Sprungtabelle $908000, Europa-ROM; docs/sprites.md): ein Takt je
// Figur und Bild setzt aus dem Animationsskript die Metasprite-Zeiger (+$06 Körper, +$09 Füße), Wartezähler,
// Schleifenmarke und Tempo. Geprüft Aufruf für Aufruf gegen die Spur tools/mesen/sprite_anim.lua.
//
// Die VM arbeitet auf dem Figurenblock, wie er im WRAM steht (174 Byte), weil einzelne Opcodes ($32, $39)
// beliebige Felder setzen; actor_from_block() liest daraus die Figur mit Bedeutung. Was die Opcodes außerhalb der
// Animation auslösen (Bewegung $41/$42 über $8FAD02, Ton $2E, Paletten $4B, Skriptaufrufe in $53), ist nicht
// nachgebaut: der Takt meldet es in AnimTick::outside, damit die Spiellogik es übernimmt.
#include <array>
#include <cstdint>
#include <string>

#include "sprite/actor.h"
#include "sprite/sprite_rom.h"

namespace evermore {

using ActorBlock = std::array<std::uint8_t, 0xAE>;

struct AnimTick {
    bool complete = true;         // false: ein Opcode, dessen Wirkung von fremdem Zustand abhängt ($1F Zufall, $54)
    std::uint8_t stopped_at = 0;  // der Opcode dazu
    std::string outside;          // ausgelöste, nicht nachgebaute Wirkungen, z. B. "41 2E"
};

// Ein Takt für die Figur am WRAM-Platz entity (die VM unterscheidet Figuren nach ihrer Adresse, $D083ED, $D08926).
AnimTick anim_tick(const SpriteRom& rom, ActorBlock& block, std::uint16_t entity);

// Felder mit Bedeutung aus dem Block (Versätze wie actors_from_wram).
Actor actor_from_block(const ActorBlock& block);

}  // namespace evermore

#pragma once
// Gruppe des neuen Spiels ($8F803C, aus $808CC1 gleich nach $8FB15D): Sätze von Junge und Hund ($0A26, $0A70) aus der
// ROM, Ausrüstung (Waffe des Jungen $8F91E6 mit $8F81C9, Hund $8F9441), dann die Figurenblöcke $4E89 und $4F37 wie
// LOAD_NPC_B über $8FB055 an (0, 0), in die Zeichenkette, mit Paletten. Belegt mit dem Schreib-Mitschnitt von Bild
// 2619 (secret-of-evermore-re tools/mesen/intro_write_watch.lua) und dem WRAM-Abzug davor und danach
// (tools/mesen/intro_wram_dump.lua).
//
// Die Werte nach Stufe und Ausrüstung rechnet recompute_boy_stats/recompute_dog_stats (party_stats.cpp). Nicht
// nachgebaut, weil der Vorspann es nicht braucht: die Zahlen im HUD-Puffer ($8F911A); sie bleiben, wie sie im Speicher
// stehen.
#include <cstdint>
#include <span>

#include "scene/actors.h"
#include "script/vm.h"

namespace evermore {

void new_party(script::Vm& vm, ActorEngine& engine);

// Ausrüstung übernehmen ($8F91E6, $8F9441): im neuen Spiel und am Anfang jedes Figurendurchlaufs ($8FAF65); Skripte
// wechseln so etwa den Hund ($2443). Ohne neue Werte ($2441/$2443 = 0, $243D/$243F negativ) ohne Wirkung.
void equip_party(script::Vm& vm, ActorEngine& engine);

// Kartenlader $908F3E: gezeigte Waffe vergessen ($1436 = $FFFF), Waffe ($235F) und Hund ($2363) neu anfordern, wenn
// keine Anforderung offen ist; der nächste Figurendurchlauf übernimmt sie (equip_party).
void request_gear_again(script::Vm& vm);

// $8F8388 und $8F855D: die Werte von Junge ($0A35-$0A47) und Hund ($0A7F-$0A91) neu.
void recompute_boy_stats(std::span<std::uint8_t> wram, const SpriteRom& rom);
void recompute_dog_stats(std::span<std::uint8_t> wram, const SpriteRom& rom);

// $90CC1F (Ende jedes Kartenladers): Farbe 15 der OBJ-Zeilen im Palettenpuffer 0, Merker der Zeilen 0-5 leer, Zeile 6
// und 7 neu aus den Paletten von Junge ($0A2F) und Hund ($0A79), Farbe 190 aus $0F52.
void load_party_palettes(script::Vm& vm, ActorEngine& engine);

}  // namespace evermore

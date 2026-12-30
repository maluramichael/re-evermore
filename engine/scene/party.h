#pragma once
// Gruppe des neuen Spiels ($8F803C, aus $808CC1 gleich nach $8FB15D): Sätze von Junge und Hund ($0A26, $0A70) aus der
// ROM, Ausrüstung (Waffe des Jungen $8F91E6 mit $8F81C9, Hund $8F9441), dann die Figurenblöcke $4E89 und $4F37 wie
// LOAD_NPC_B über $8FB055 an (0, 0), in die Zeichenkette, mit Paletten. Belegt mit dem Schreib-Mitschnitt von Bild
// 2619 (secret-of-evermore-re tools/mesen/intro_write_watch.lua) und dem WRAM-Abzug davor und danach
// (tools/mesen/intro_wram_dump.lua).
//
// Die Werte nach Stufe und Ausrüstung ($8F8388, $8F855D, z. B. $0A3F-$0A43 und $0A89-$0A8D) rechnet
// combat/party_values; ohne die Kampfbänke (Testdaten) bleiben sie, wie sie im Speicher stehen.
#include <cstdint>
#include "core/span.h"

#include "combat/party_values.h"
#include "scene/actors.h"
#include "script/vm.h"

namespace evermore {

void new_party(script::Vm& vm, ActorEngine& engine);

// Ausrüstung übernehmen ($8F91E6, $8F9441): im neuen Spiel und am Anfang jedes Figurendurchlaufs ($8FAF65); Skripte
// wechseln so etwa den Hund ($2443). Ohne neue Werte ($2441/$2443 = 0, $243D/$243F negativ) ohne Wirkung.
// true: die HP-Zahlen im HUD sind neu zu schreiben ($8F911A nach Gegenstand dazu oder weg).
bool equip_party(script::Vm& vm, ActorEngine& engine);

// Kartenlader $908F3E: gezeigte Waffe vergessen ($1436 = $FFFF), Waffe ($235F) und Hund ($2363) neu anfordern, wenn
// keine Anforderung offen ist; der nächste Figurendurchlauf übernimmt sie (equip_party).
void request_gear_again(script::Vm& vm);

// $8F8388 (Junge) bzw. $8F855D (Hund): Werte aus Stufe und Ausrüstung in den Satz ($0A26 bzw. $0A70, beim
// Kolbenschlag auch $146A), die HP der Figur auf das neue Höchstmaß begrenzt.
void refresh_party_values(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, combat::PartyMember who);

// $8F8310 (Junge) bzw. $8F84E5 (Hund): eine Stufe mehr, neue Grenze und Werte, volle HP.
void level_up(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, combat::PartyMember who);

// $8FC03A: hit points up to the most the record of the figure allows, and no damage is still to come. The caller
// writes the number in the HUD.
void heal_figure(script::Vm& vm, std::uint16_t figure, std::uint16_t amount);

// $91B896: all status effects of kind 2 off a figure, with only one the effect $154 instead.
// ponytail: without calculating the values again; the engine does not put status effects on anyone yet.
void remove_status_effects(script::Vm& vm, std::uint16_t figure, bool only_one = false);

// $90CDFF (Tod): die Palette der gefallenen Figur (Junge oder Hund) neu in ihre Zeile.
void restore_party_palette(script::Vm& vm, ActorEngine& engine, std::uint16_t figure);

// $90CC1F (Ende jedes Kartenladers): Farbe 15 der OBJ-Zeilen im Palettenpuffer 0, Merker der Zeilen 0-5 leer, Zeile 6
// und 7 neu aus den Paletten von Junge ($0A2F) und Hund ($0A79), Farbe 190 aus $0F52.
void load_party_palettes(script::Vm& vm, ActorEngine& engine);

}  // namespace evermore

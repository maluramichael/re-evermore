#pragma once
// New game party setup ($8F803C, from $808CC1 just after $8FB15D): boy and dog records ($0A26, $0A70) from the
// ROM, equipment (boy's weapon $8F91E6 with $8F81C9, dog $8F9441), then character blocks $4E89 and $4F37 as
// LOAD_NPC_B via $8FB055 at (0, 0), into the chain, with palettes. Verified against the write capture at frame
// 2619 (secret-of-evermore-re tools/mesen/intro_write_watch.lua) and the WRAM dumps before and after
// (tools/mesen/intro_wram_dump.lua).
//
// Values from level and equipment ($8F8388, $8F855D, for example $0A3F-$0A43 and $0A89-$0A8D) are calculated by
// combat/party_values; without combat banks (test data), they remain as stored in memory.
#include <cstdint>
#include "core/span.h"

#include "combat/party_values.h"
#include "scene/actors.h"
#include "script/vm.h"

namespace evermore {

void new_party(script::Vm& vm, ActorEngine& engine);
void restore_party_progress(script::Vm& vm, const ActorEngine& engine);

// Apply equipment ($8F91E6, $8F9441): in a new game and at the start of every character pass ($8FAF65); scripts
// use this to switch the dog, for example ($2443). No effect without new values ($2441/$2443 = 0, $243D/$243F
// negative). true: HP numbers in the HUD must be rewritten ($8F911A after adding or removing an item).
bool equip_party(script::Vm& vm, ActorEngine& engine);

// Map loader $908F3E: forget shown weapon ($1436 = $FFFF), request weapon ($235F) and dog ($2363) again if
// no request is pending; the next character pass applies them (equip_party).
void request_gear_again(script::Vm& vm);

// For a jump past the story's scripts: this form of the dog ($2443, offset into the table $8F9433). The next character
// pass applies it (equip_party).
void request_dog(evermore::span<std::uint8_t> wram, std::uint16_t form);

// Drop the source map's recolors so the loader starts with the equipment palettes before the next map script runs.
void reset_teleport_party_palettes(script::Vm& vm, const SpriteRom& rom);

// $8F8388 (boy) or $8F855D (dog): copy values from level and equipment into the record ($0A26 or $0A70, also $146A
// for a piston hit), and cap the character's HP at the new maximum.
void refresh_party_values(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, combat::PartyMember who);

// $8F8310 (boy) or $8F84E5 (dog): one level up, new threshold and values, full HP.
enum class LevelNotice : std::uint8_t { Show, Quiet };
void level_up(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, combat::PartyMember who,
              LevelNotice notice = LevelNotice::Show);
void raise_party_levels(span<std::uint8_t> wram, const combat::CombatRom& rom, unsigned count);
void equip_party_weapon(script::Vm& vm, ActorEngine& engine, std::uint16_t weapon);

// $8FC03A: hit points up to the most the record of the figure allows, and no damage is still to come. The caller
// writes the number in the HUD.
void heal_figure(script::Vm& vm, std::uint16_t figure, std::uint16_t amount);

// $91B896: all status effects of kind 2 off a figure, with only one the effect $154 instead.
// ponytail: without calculating the values again; the engine does not put status effects on anyone yet.
void remove_status_effects(script::Vm& vm, std::uint16_t figure, bool only_one = false);

// $90CDFF (death): reload the fallen character's palette (boy or dog) into its row.
void restore_party_palette(script::Vm& vm, ActorEngine& engine, std::uint16_t figure);

// $90CC1F (end of each map load): color 15 of OBJ rows in palette buffer 0, clear row markers 0-5, reload rows 6
// and 7 from the boy ($0A2F) and dog ($0A79) palettes, color 190 from $0F52.
void load_party_palettes(script::Vm& vm, ActorEngine& engine);

}  // namespace evermore

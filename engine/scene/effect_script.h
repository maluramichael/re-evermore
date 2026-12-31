#pragma once
// Effect scripts: what an item of the ring menu does to its target ($8E8CA7, tick $9198EE). A running effect is one of
// eight slots of $40 bytes from $7E3364 in the memory of the scene, with its script in bank $91 (words: command, then
// operands), its animation, its caster and its targets. The main loop runs every slot once per pass, between the
// display list of the figures and the damage numbers; while a ring is open everything stands.
// Derivation: docs/slice/ringmenue.md, "Using an item".
//
// A second list of eight longer slots ($7E3564, $76 bytes each) runs after it, for the formulas with a ball that flies
// to the target (scene/effect_ball, scene/formula).
//
// Built are the commands of the items in item_use, of the formula Flash and of the spells in scene/script_spell. A
// command without a counterpart ends its slot and is reported.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "core/span.h"

#include "core/bytes.h"
#include "scene/actors.h"
#include "scene/field.h"
#include "script/vm.h"
#include "sprite/actor.h"
#include "sprite/sprite_snes.h"

namespace evermore {

// Passes the figure of particles still runs; the scripts wait for 0.
inline constexpr std::uint16_t kParticlePasses = 0x15CE;

// How an item picks its target and what it starts ($C500EA, $C500F8, $C50106).
struct ItemUse {
    std::uint16_t item = 0;         // number in the ring and in the bag ($2315 + item)
    std::uint16_t target_mode = 0;  // FieldTarget
    std::uint16_t script = 0;       // byte offset in the script table $9180A6
    std::uint16_t amount = 0;       // hit points
};
// Nothing for an item whose effect is not built: Wings, Pixie Dust (a status effect), Call Bead and the pouch.
std::optional<ItemUse> item_use(Bytes rom, std::uint16_t item);

// $919795: every slot of both lists free (map loader).
void clear_effect_scripts(evermore::span<std::uint8_t> wram);
// $919759: the first free slot, 0 if all are taken.
std::uint16_t free_effect_slot(Bytes wram);
// Takes one piece out of the bag and starts the effect on target in a free slot; with none free nothing happens.
void start_item_effect(script::Vm& vm, const ItemUse& use, std::uint16_t caster, std::uint16_t target);

// $919777: the first free slot of the second list, 0 if all are taken.
std::uint16_t free_spell_slot(Bytes wram);
// $8E8958, $8CD521: starts the script at a byte offset of the script table once per target (at most eight), each in a
// slot of the second list, and returns how many it started. The caller has checked that there is a free slot. If it is
// the last one, all targets share it. If the slots run out later, the targets left over get nothing: they stay in the
// list of the first slot, but behind a 0.
struct SpellEffect {
    std::uint16_t script = 0, caster = 0, strength = 0;
};
std::size_t start_spell_effects(script::Vm& vm, const SpellEffect& spell, const std::vector<std::uint16_t>& targets);
// $8CD583: the script in a slot of the first list that all targets share, at most eight. The caller has checked that
// there is a free slot.
void start_shared_effect(script::Vm& vm, const SpellEffect& spell, const std::vector<std::uint16_t>& targets);

// What one pass of the effects asks of the scene.
struct EffectScriptTick {
    std::vector<std::uint16_t> sounds;
    std::vector<std::uint16_t> hp_changed;  // figures whose number in the HUD is written again
    std::vector<ShotSprite> sprites;        // pictures at the figures, sorted into the display list with them
    std::vector<SpriteDraw> direct;         // particles and balls, drawn at once, before the numbers
    std::string unsupported;
};
EffectScriptTick tick_effect_scripts(script::Vm& vm, ActorEngine& actors);

// The palette part of the map pass ($90CBB8), after the color cycles of the map: cycles an effect runs on a sprite row
// ($90D582, slots 16 to 31) and the blend of the background rows 1 to 7 ($90D4A4).
void tick_effect_colors(script::Vm& vm, ActorEngine& actors, Field& field);

}  // namespace evermore

#pragma once
// The color cycles of the sprite rows ($90D582). The 32 places of the original lie in its memory; the engine keeps the
// first 16 (background rows) in Field and the others there.
#include <array>
#include <cstddef>
#include <cstdint>

#include "scene/actors.h"
#include "scene/field.h"
#include "script/host.h"
#include "script/vm.h"

namespace evermore {

using ColorCycles = std::array<Field::CycleSlot, 32>;
inline constexpr std::size_t kSpriteCycles = 16;  // first place of the sprite rows, two places per row

// All 32 places, those of the background rows free.
ColorCycles load_sprite_cycles(const script::Vm& vm);
void store_sprite_cycles(script::Vm& vm, const ColorCycles& cycles);

inline constexpr std::uint16_t kRowPalette = 0x23CB;  // palette for the sprite row of $B6, 0: it keeps its colors

// Script command $B6 ($8CEC5E): a sprite row first gets the palette the script put into $23CB ($8CEC9A), then the cycle
// takes a place of its row ($90D532).
void start_color_cycle(script::Vm& vm, ActorEngine& actors, Field& field, const script::ScriptHost::ColorCycle& cycle);

}  // namespace evermore

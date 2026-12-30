#pragma once
// The color cycles of the sprite rows ($90D582). The 32 places of the original lie in its memory; the engine keeps the
// first 16 (background rows) in Field and the others there.
#include <array>
#include <cstddef>

#include "scene/field.h"
#include "script/vm.h"

namespace evermore {

using ColorCycles = std::array<Field::CycleSlot, 32>;
inline constexpr std::size_t kSpriteCycles = 16;  // first place of the sprite rows, two places per row

// All 32 places, those of the background rows free.
ColorCycles load_sprite_cycles(const script::Vm& vm);
void store_sprite_cycles(script::Vm& vm, const ColorCycles& cycles);

}  // namespace evermore

#pragma once

#include <cstddef>
#include <cstdint>

#include "core/span.h"

namespace evermore {

namespace menu {
class RingRom;
}

enum class PartyCheat : std::uint8_t { Everything, CallBeads, Money, Act1, Act2, Act3, Act4, Levels, JaguarRing };

void give_everything(const menu::RingRom& rom, span<std::uint8_t> wram);

// A choice for a place of the alchemy ring: 0 leaves it empty, n is formula n - 1 in the order of the ROM.
constexpr int kFormulaChoices = 36;
int formula_choice(span<const std::uint8_t> wram, std::size_t place);
// wanted, or the next choice in direction (1 or -1) that no other place holds.
int free_formula_choice(span<const std::uint8_t> wram, std::size_t place, int wanted, int direction);
// Puts the choice into the place. A formula is marked as known and gets 99 of both ingredients.
void set_alchemy_place(const menu::RingRom& rom, span<std::uint8_t> wram, std::size_t place, int choice);

}  // namespace evermore

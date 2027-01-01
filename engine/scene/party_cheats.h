#pragma once

#include <cstdint>

#include "core/span.h"

namespace evermore {

namespace menu {
class RingRom;
}

enum class PartyCheat : std::uint8_t { Everything, CallBeads, Money, Act1, Act2, Act3, Act4, Levels, JaguarRing };

void give_everything(const menu::RingRom& rom, span<std::uint8_t> wram);

}  // namespace evermore

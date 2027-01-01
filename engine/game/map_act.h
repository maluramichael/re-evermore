#pragma once
// What the story has set by the time the player reaches a map: the teleporter skips the scripts that do it.
#include <cstdint>
#include <optional>
#include "core/span.h"

namespace evermore::game {

struct ActState {
    std::uint8_t dog = 0;       // form of the dog ($2443): offset into the table $8F9433
    std::uint8_t currency = 0;  // $2348: offset of the purse in script::kMoney
};

// nullopt: a map outside the story (title, unused map).
std::optional<ActState> act_state(int map);

// Writes what belongs to the act of this map into the memory for a jump. The start script of the map runs later and
// may still choose another dog.
void enter_act(evermore::span<std::uint8_t> wram, int map);

}  // namespace evermore::game

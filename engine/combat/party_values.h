#pragma once
// Values of boy and dog by level and equipment ($8F8388, $8F855D): maximum HP, attack, defence,
// magic defence, accuracy and evasion from the level tables in bank $8C, plus bonuses, weapon,
// ammunition and armour. Pure function: the scene reads the state, calls it and writes the records ($0A26, $0A70).
#include <array>
#include <cstdint>
#include <optional>

#include "combat/data.h"
#include "combat/rules.h"

namespace evermore::combat {

struct PartyGear {
    std::uint16_t level = 0;  // $0A50 or $0A9A
    // $2261-$2263 as words: single bits choose a second table per value, $2261 bit 5 strengthens the armour.
    std::uint16_t flags2261 = 0, flags2262 = 0, flags2263 = 0;
    // Bonuses in the figure block (+$A0 to +$A8).
    std::uint16_t attack_bonus = 0, defense_bonus = 0, evade_bonus = 0, hit_bonus = 0, magic_defense_bonus = 0;
    std::uint16_t weapon = 0;              // boy: $0ABA, 0 = none
    std::uint8_t ammo_kind = 0;            // boy: $2349, chosen sort * 2
    std::array<std::uint16_t, 3> armor{};  // data pointers in bank $C4: boy $0AC0-$0AC4, dog $0ABE; 0 = empty
    std::uint16_t dog_collar = 0;          // dog: $2363
};

struct PartyValues {
    std::uint16_t max_hp = 0, attack = 0, defense = 0, magic_defense = 0, hit = 0, evade = 0;
    std::optional<std::uint16_t> butt_power;  // $146A: butt stroke, only with the bazooka
};

PartyValues party_values(PartyMember who, const PartyGear& gear, const CombatRom& rom);

}  // namespace evermore::combat

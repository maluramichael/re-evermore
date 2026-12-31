#pragma once
// Messages the original does not take from the scripts but builds in WRAM: $80B37A hands out one of eight buffers of
// 64 bytes from $7E3074 on (pointer $0B57), the routine puts name, text and number there and queues the pointer
// ($8CC8E4, script/text_box.h). Texts and item names come in the chosen language (text/language.h).
#include <cstddef>
#include <cstdint>
#include "core/span.h"

#include "combat/data.h"
#include "combat/rules.h"

namespace evermore {

inline constexpr std::size_t kMessageBuffer = 0x0B57;  // the next free buffer

// $8F973A: "<weapon> is now level <n>". weapon: index as in $0ABA.
void weapon_level_message(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, std::uint16_t weapon,
                          std::uint16_t level);
// $8F979D: "Dog attack now level <n>".
void dog_attack_message(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, std::uint16_t level);
// $8F8692: "Received <n> <currency>". currency: $2348, three per currency.
void money_message(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, std::uint16_t amount,
                   std::uint8_t currency);
// $8F8344, $8F8519: "<name> reaches level <n>".
void party_level_message(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, combat::PartyMember who,
                         std::uint16_t level);
// $91CC3C: "<formula> now level <n>". formula: twice its number. Messages that still wait are dropped.
void formula_level_message(evermore::span<std::uint8_t> wram, const combat::CombatRom& rom, std::uint16_t formula,
                           std::uint16_t level);

}  // namespace evermore

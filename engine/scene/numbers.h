#pragma once
// Numbers above characters: damage and "miss". State in the WRAM image as in the original: four slots of $1B bytes from
// $7E0ECA, allocated in the ring ($0F36), plus the digit color ($0F52-$0F5A, OBJ color 190). Created on hit
// ($90D87B), moved and drawn each main loop pass by a small script runner ($90D800).
//
// Slot: +$00 remaining frames of the step, +$02 script pointer in bank $90 (0 = free), +$04 target character, +$06
// digit count, +$07 digit spacing, +$08 height per digit, +$0D rise per digit, +$12 frame per digit, +$17 value,
// +$19 color (BGR555, also the type).
#include <cstdint>
#include <optional>
#include <vector>
#include "core/span.h"

#include "sprite/sprite_rom.h"
#include "sprite/sprite_snes.h"

namespace evermore {

inline constexpr std::uint16_t kMissNumber = 0xFFFF;   // "daneben" statt einer Zahl
inline constexpr std::uint16_t kDamageColor = 0x017F;  // Farbe des Schadens
inline constexpr int kNumberColorIndex = 190;          // CGRAM

// $90D87B: a number above character target. If a young number of the same color is still there, add to it.
void show_number(evermore::span<std::uint8_t> wram, std::uint16_t value, std::uint16_t color, std::uint16_t target);

// $90D800: one pass per occupied slot; digits are sent to draws as direct draw commands ($809032).
// Returns the new digit color when it changes (CGRAM kNumberColorIndex).
std::optional<std::uint16_t> tick_numbers(evermore::span<std::uint8_t> wram, const SpriteRom& rom,
                                          std::vector<SpriteDraw>& draws);

// $90D2C9: move each component of color from toward to by amount/256, truncated toward from (amount $100: to).
std::uint16_t mix_number_color(std::uint16_t from, std::uint16_t to, std::uint16_t amount);

}  // namespace evermore

#pragma once
// Party HUD at the bottom of the screen: One BG3 box each for the boy and dog ($8F86E6, $8F8979, $8F87D4).
// The game state holds the original fields: $0B29 (bit 0 on, bit 1 drawn, bit 2 boy's box off, bit 3 dog's
// box off), column and row for each box ($051D/$051F boy, $0561/$0563 dog), and hidden figures in $2261 (bit 1
// boy, bit 0 dog). If one is absent, the other box is centered. The SNES output draws them (hud_box in
// scene/field_snes.h).
#include <cstdint>
#include <optional>
#include "core/span.h"

#include "scene/field.h"

namespace evermore {

// Default box positions from $8F8728-$8F87CD (part of $8F86E6, called when loading the title map in the
// original): Boy at column 3, dog at column 19, both at row 25. The renderer uses template $CF8000 instead
// of the box tile words stored there ($0521-$0533, $0545-$0551 and the dog's words).
void init_hud_boxes(evermore::span<std::uint8_t> wram);

// One pass of $8F8979 leaves the BG3 area alone, clears rows 24-27 ($8F8A20, HUD off), or clears and redraws
// the boxes ($8F87D4, HUD on and not yet drawn).
enum class HudDraw : std::uint8_t { None, Clear, Draw };

// $8F8979: Update bits 1-3 of $0B29 and columns from $2261, then decide what to draw.
HudDraw hud_pass(evermore::span<std::uint8_t> wram);

// Box for a figure (boy or dog, determined by location in memory), with column, row and hit points. on if
// the HUD is enabled, the figure exists and its box is enabled.
Field::Hud boy_hud(evermore::span<const std::uint8_t> wram);
Field::Hud dog_hud(evermore::span<const std::uint8_t> wram);

// Rebuild after a screen cleared the BG3 area: $8F86E6 positions the boxes and enables the HUD ($0B29 = 1).
// $8F87D4 sets "drawn" after drawing.
void reset_hud(evermore::span<std::uint8_t> wram);
void mark_hud_drawn(evermore::span<std::uint8_t> wram);
// Clear only "drawn" ($9092B1, map loader). The next hud_pass rebuilds the boxes.
void forget_hud(evermore::span<std::uint8_t> wram);

// Box as drawn by $8F87D4 on rebuild (box 0 boy, 1 dog). on if the figure exists, is visible ($2261) and its
// box is enabled. The routine ignores the HUD enable bit ($0B29 bit 0).
Field::Hud rebuilt_hud_box(evermore::span<const std::uint8_t> wram, int box);

// Charge row under the HP ($8F8ABA): The two bars use separate character slots, even in a centered box.
struct ChargeRow {
    enum class Kind { Percent, Solid, BoyBar, DogBar };
    Kind kind = Kind::Percent;
    int value = 0;  // Percentage or raw charge for a bar.
    bool is_bar() const { return kind == Kind::BoyBar || kind == Kind::DogBar; }
};

// One pass for the boy's or dog's charge row (figure: figure block), only with the box visible. At full
// charge it shows "100%" for 15 passes (counter $0B4D or $0B4F), then a solid bar. Above $0400 every pass
// rebuilds the bar without touching this counter. An empty result keeps the previous row.
std::optional<ChargeRow> charge_row(evermore::span<std::uint8_t> wram, std::uint16_t figure);

// One pass of the warning at low HP ($8F8A55), only for the boy and only while his box is visible: with at most 50 HP
// and at most a quarter of the maximum, true every 18th pass. After five times it is silent until his HP change.
bool low_hp_warning(evermore::span<std::uint8_t> wram);

}  // namespace evermore

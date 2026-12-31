#pragma once
// SNES output for the ring menu (state: scene/field_ring). CGRAM holds the dimmed map and gray enemies, with icon
// palettes in OBJ rows 0 through 2. Draw the cursor, marker and icons ahead of the HUD figure and actors, and
// restore the colors on close. A renderer without SNES limits draws the ring from FieldRing itself.
#include <array>
#include <cstdint>
#include <vector>

#include "core/bytes.h"
#include "scene/field.h"
#include "scene/field_ring.h"
#include "scene/map_snes.h"
#include "sprite/sprite_snes.h"

namespace evermore {

class RingSnes {
public:
    // rom must outlive the renderer.
    explicit RingSnes(Bytes rom) : rom_(rom) {}

    // On open, load a gray palette into OBJ row 4 ($90CCD8, not for a shop) and halve the map colors ($90D013).
    void darken(const FieldRing& ring, const Field& field, MapSnes& out);
    // At most three distinct palettes can be loaded for the icons ($90CF10).
    void load_palettes(const FieldRing& ring, MapSnes& out);
    // Drawing order ($8EB520, $8EB33D): cursor, then marker and icon for each entry. frame_counter is the frame
    // counter $0100 for the blinking icon.
    std::vector<SpriteDraw> draws(const FieldRing& ring, Bytes wram, bool cursor, std::uint16_t frame_counter) const;
    // Restore map and OBJ colors on close ($90D043, $90CC8C).
    void restore(const Field& field, Bytes wram, MapSnes& out) const;

private:
    std::uint8_t place_palette(std::uint16_t palette, MapSnes& out);
    std::vector<SpriteDraw> coin_draws(Bytes wram) const;

    Bytes rom_;
    // OBJ colors before the ring. The original restores them from its palette buffer ($7E6289). The engine only
    // keeps all rows in CGRAM.
    std::array<std::uint16_t, 128> obj_before_{};
    std::array<std::uint16_t, 3> slots_{};                              // Occupied icon palettes ($128A)
    std::uint8_t coin_attribute_ = 0, price_back_attribute_ = 0;        // of a shop ring ($0DF9, $0DE9)
    std::array<std::uint8_t, menu::RingList::kMax> icon_attributes_{};  // Palette bits per icon (+$0C)
};

}  // namespace evermore

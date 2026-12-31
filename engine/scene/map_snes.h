#pragma once
// SNES output for a scripted map (state: scene/script_map): Map output (FieldSnes), figures (PlayerSnes),
// OBJ colors, BG3 text and HUD boxes, and screen settings. The whole value passes to the next scene. In
// the original the same main loop continues with the same leftovers. This matches the original's output.
// A renderer without SNES limits can draw the map, text windows and figures directly.
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "scene/actors.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "scene/player_snes.h"
#include "scene/text_screen.h"
#include "scene/text_screen_snes.h"
#include "sprite/obj_palette_snes.h"

namespace evermore {

class MapSnes {
public:
    // rom: Sprite data, palettes, window tile and HUD graphics. Must outlive the renderer.
    explicit MapSnes(Bytes rom);

    // New game after name entry (before: its picture): VRAM leftovers, OBJ colors and OAM, HUD graphics,
    // window tiles $3FE/$3FF and BG3 tilemap mirror.
    void new_game(const PpuState& before);
    // Resume from a dump (field: after Field::restore_from_wram): Map, figures, OBJ colors, BG3 and screens as
    // shown by frame base and the WRAM image.
    void restore(const Field& field, evermore::span<const std::uint8_t> wram, const PpuState& base);

    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): map_ is set from load_map onward.
    FieldSnes& map() { return *map_; }
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): map_ is set from load_map onward.
    const FieldSnes& map() const { return *map_; }
    bool has_map() const { return map_.has_value(); }
    // Map loader: New map output using VRAM before loading and leftovers from the previous map.
    void load_map(const Field& field, FieldCarry carry, evermore::span<const std::uint8_t> vram_before);
    void drop_map() { map_.reset(); }

    TextScreenSnes& text() { return text_; }
    const TextScreenSnes& text() const { return text_; }
    PlayerSnes& figures() { return figures_; }
    const PlayerSnes& figures() const { return figures_; }
    const PpuState& before() const { return before_; }
    // TM, TS, CGADSUB, CGWSEL: The loader, $82 and $83 write them directly to registers.
    std::array<std::uint8_t, 4> layers{};

    // Map loader in forced blanking ($90CBCD, $90D043, $808E99). colors are the OBJ colors loaded from the
    // palette buffer. Applies with apply_loader_output() before the renderer writes figures or colors again.
    void request_loader_output(std::vector<std::uint16_t> colors) { loader_colors_ = std::move(colors); }
    void apply_loader_output();
    // Palette ptr (bank $90) in OBJ row row ($90CFDB, ring menu). Reaches CGRAM on the next NMI.
    void load_obj_palette(int row, std::uint16_t ptr) { obj_colors_.load(row, ptr, false); }
    // HUD colors (CGRAM 8-15) when the scene changes them (Game Over).
    void set_hud_colors(const std::array<std::uint16_t, 8>& colors) {
        std::copy(colors.begin(), colors.end(), before_.cgram.begin() + 8);
    }
    // CGRAM colors 128 through 255 as held by the PPU.
    const std::array<std::uint16_t, 128>& obj_colors() const { return obj_colors_.cgram; }
    // The next NMI transfers the OBJ color queue ($8085FA) to CGRAM.
    void queue_colors(const std::vector<ObjColorUpload>& uploads);
    // NMI at frame start: Transfer the previous frame's requests to the PPU.
    void nmi();

    // Figures and OBJ colors on a picture other than the map (status pages).
    void write_sprites(PpuState& s) const {
        figures_.write(s);
        obj_colors_.write(s);
    }
    // Return from a menu background ($8EE08B, $9092CC, $8CAED7) using its leftovers. Reload map graphics,
    // tilemaps, the window system with frame style style, and HUD graphics. put_hud_box then draws the boxes.
    void return_from_menu(const Field& field, const PpuState& menu, std::uint16_t style);

    // End of flight ($80BC26-$80BC72, then $8EE08B and $8CAED7): Clear VRAM and CGRAM from color 16, reset sprite
    // tables, and restore map registers, HUD graphics and the window system using frame style style. put_hud_box
    // then draws the boxes. The original postpones loading the map graphics until the next map change.
    void return_from_flight(std::uint16_t style);

    // HUD boxes on BG3: Clear the area ($8F8A20, rows 24-27) and draw one box ($8F87D4).
    void clear_hud_area();
    void put_hud_box(const Field::Hud& box);
    // $8F87D4 draws the box without numbers. put_hud_hp adds the numbers once both boxes are drawn.
    void put_hud_frame(const Field::Hud& box);
    // Only a box's "HP/max" numbers ($8F911A) and its charge row ($8F8ABA).
    void put_hud_hp(const Field::Hud& box);
    void put_hud_charge(const Field::Hud& box, bool solid, int percent);

    // SNES-format frame: Previous scene leftovers, map, figures, OBJ colors, screen settings and text.
    // memory: WRAM image with the window records.
    void compose(const Field& field, std::uint8_t inidisp, const TextScreen& text,
                 evermore::span<const std::uint8_t> memory, PpuState& out);

private:
    Bytes rom_;
    std::optional<FieldSnes> map_;
    PlayerSnes figures_;
    ObjPaletteSnes obj_colors_;
    std::optional<std::vector<std::uint16_t>> loader_colors_;
    TextScreenSnes text_;
    HudAssets hud_;  // HUD characters and colors ($CF86E6) stay in VRAM even when the HUD is hidden.
    PpuState before_;
};

}  // namespace evermore

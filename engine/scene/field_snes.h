#pragma once
// SNES output for the map scene. Converts field state (scene/field) into the game's VRAM, CGRAM and BG
// registers. For byte equality with the original this tracks 32x32 tilemap rings streamed one row and one
// column per frame ($9098FF) through WRAM buffers, bank $7F leftovers from earlier maps, DMA and word queues
// until the NMI, and the tilemap budget for object stamps. A renderer without SNES limits can omit these details.
//
// VRAM: BG characters at byte $4000, BG1 tilemap at $0000, BG2 at $0800 (each 32x32 entries of 16x16 pixels),
// HUD on BG3 (tilemap $1000, bars $3E0-$3E7, static characters $3E9-$3FD). CGRAM: rows 1 through 7, and 8-15 with the
// HUD.
#include <array>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>
#include "core/span.h"

#include "gfx/ppu.h"
#include "gfx/wide_layout.h"
#include "scene/field.h"

namespace evermore {

// WRAM contents that survive a map change and reach VRAM:
// - Bank $7F: The loader writes only the pointer table ($7F0000, w*h words), stamps (8-byte records with BG1,
//   BG2, collision, 0), and one initialized record. At the bottom edge of the map, fill and streaming read
//   past the grid into records from earlier maps.
// - Streaming buffers: The whole row or column is written each time. The part outside the new entries retains
//   old contents, including from the previous map.
// The chain starts at the title (map 97, same fill and streaming routines) with zeroes (Mesen RAM startup
// state set to zeroes, random contents on hardware).
struct FieldCarry {
    std::vector<std::uint8_t> bank7f;  // Empty means zeroes.
    std::array<std::array<std::uint16_t, 32>, 2> row_buffer{}, col_buffer{};
};

// Carryover from a WRAM dump (128 KB, $7E0000 at 0): Bank $7F and streaming buffers.
FieldCarry carry_from_wram(evermore::span<const std::uint8_t> wram);
// The inverse writes carryover to the same locations in a WRAM image (128 KB). An empty bank $7F is left as is.
void carry_to_wram(const FieldCarry& carry, evermore::span<std::uint8_t> wram);

// HUD graphics: $CF86E6 loads characters $3E9-$3FE to VRAM $3E90 ($C4:3D44) and colors to CGRAM 8-15
// ($C4:3EA4). $CF9133 draws the box (10x3 entries, template $CF8000). Another part of the game then overwrites
// character $3FE ($00 or $FF in all checkpoints). That part is omitted here.
struct HudAssets {
    std::vector<std::uint8_t> chars;        // Characters $3E9-$3FD, 0x150 bytes, 2 bpp
    std::array<std::uint16_t, 8> colors{};  // CGRAM 8-15 (BG3 palettes 2 and 3)
    std::array<std::uint16_t, 30> box{};    // Row by row
};
HudAssets read_hud_assets(evermore::span<const std::uint8_t> rom);
// Hit point box as at $CF9150: hp right-aligned before "/", max_hp left-aligned after it, digits without
// leading zeroes ($80870C). Two-digit values (30/30) are verified. The middle row shows $2BFF as in the
// checkpoints. The charge pass replaces it.
std::array<std::uint16_t, 30> hud_box(const HudAssets& hud, int hp, int max_hp);

// Box without hit points, with an empty charge row.
std::array<std::uint16_t, 30> hud_frame(const HudAssets& hud);
struct ChargeRow;
// $8F8ABA: percentage, solid row or four mirrored characters.
std::array<std::uint16_t, 8> hud_charge_entries(ChargeRow charge);
std::array<std::uint8_t, 64> hud_charge_tiles(int charge);

class FieldSnes {
public:
    // carry: Previous map state (carry()), empty on the first load. vram_before (64 KB, optional): VRAM before
    // loading. As in the original, block 3 goes to $4000 as scratch space and only the slots overwrite it. Gaps
    // retain block 3 or old contents. Without vram_before, characters come from Room::chars and gaps are 0.
    explicit FieldSnes(const Field& field, FieldCarry carry = {}, evermore::span<const std::uint8_t> vram_before = {});
    FieldCarry carry() const { return {bank7f_, row_buffer, col_buffer}; }
    void set_hud_assets(const HudAssets& hud) { hud_assets_ = hud; }

    // Game frame order as in the original ($90983E): nmi() transfers the previous frame's queues, then field
    // logic (Field::tick_*), stream(), stamp() and sync() run. At the end of the frame the PPU still shows the
    // state before this frame's ticks.
    void nmi();
    // The text renderer maintains the BG3 tilemap mirror ($7F:C800, at most 2 KB). Fill and streaming read it
    // from bank $7F when a cell beyond the bottom of the map points there (map 70: cell (36, 51) points to
    // $7F:CC60). Call this before fill() and stream().
    void set_window_mirror(evermore::span<const std::uint8_t> rows);
    // Return from a menu ($9092CC) using its VRAM. Reload graphics slots and active tile frames ($909350,
    // $90A146) and rebuild the tilemaps. Menu characters remain between slots.
    void reload(const Field& field, evermore::span<const std::uint8_t> menu_vram);
    // Flight clears all VRAM ($80BC5A) and CGRAM starting at color 16 ($90CBCD). Pending transfers are discarded.
    void clear_for_flight();
    // Rebuild the tilemaps ($90937E/$9093AF) or stream one new row and column ($9098FF) using field layer positions.
    void fill(const Field& field);
    void stream(const Field& field);
    // Continue an active object stamp ($90A4AB). Changed cells in the window go to the word queue, at most about
    // eleven words per frame ($1170).
    void stamp(Field& field);
    // Queue tile animation frame changes and updated colors.
    void sync(const Field& field);
    // Queue replacement BG colors (dimming and restoring the ring menu) in CGRAM from color first.
    void queue_colors(int first, evermore::span<const std::uint16_t> colors);

    // VRAM ($0000-$0FFF tilemaps, $4000-$BFFF characters), CGRAM 16-127 and BG registers. With HUD, also its
    // characters, CGRAM 8-15, box entries in the BG3 tilemap, and BG3 on the main screen. The text renderer writes
    // the rest of BG3 (text windows).
    void write(const Field& field, PpuState& s) const;
    // Full map view without scripts, figures or text (developer mode, engine/game). Like write(), with full
    // screen brightness, all sprites below the picture, and map color row 0. With HUD absent, only BG1 and BG2
    // are on the screens because BG3 would have no valid content. The original has no such view to compare
    // against the oracle.
    void write_view(const Field& field, PpuState& s) const;

    // Widescreen (#3726): Build a strip from s (this map's picture), shift pixels away from the viewport. Shift
    // BG1 and BG2 by shift and rebuild their tilemaps from the map cells (empty outside the map). Turn off BG3
    // and keep OBJ as is (render_wide sets the figures in the strip). Drawing the strip shows the map area
    // outside the original view.
    void write_strip(const Field& field, PpuState& s, int shift) const;
    // How far the map continues left and right of the viewport (left edge view_x, rows starting at view_y): to
    // the map edge or an empty column. Maps such as 81 place interiors side by side. Widescreen should hide the
    // neighboring room.
    WideRoom room_around(int view_x, int view_y) const;

    // Resume from a WRAM dump (after Field::restore_from_wram): Bank $7F, streaming state and buffers, characters
    // and CGRAM as the PPU shows them at frame end. Anything still in the queues arrives at nmi(). fill() leaves
    // the tilemaps as they are.
    void restore_from_wram(const Field& field, evermore::span<const std::uint8_t> wram);

    std::vector<std::uint8_t> vram = std::vector<std::uint8_t>(0x10000);
    std::array<std::uint16_t, 256> cgram{};
    // Last written top-left cell per layer ($0F92/$0F8E, $0F9A/$0F96) and WRAM buffers.
    std::array<int, 2> stream_col{}, stream_row{};
    std::array<std::array<std::uint16_t, 32>, 2> row_buffer{}, col_buffer{};  // $097A/$09BA, $08FA/$093A

private:
    bool blank_column(int cx, int row0) const;
    void load_graphic_slots();
    void sync_grid(const Field& field);
    std::uint16_t bank_word(std::uint32_t byte) const;
    std::uint16_t cell_word(int layer, std::uint32_t cell_byte) const;
    void put_tilemap(int layer, int index, std::uint16_t v, bool queued);
    void load_anim_graphic(const Field& field, std::size_t channel, int frame, bool queued);

    const Room& room_;
    std::vector<std::uint8_t> bank7f_;
    std::vector<std::pair<int, std::uint8_t>> vram_queue_;    // DMA queue ($013F): VRAM byte, value
    std::vector<std::pair<int, std::uint16_t>> word_queue_;   // Object stamps ($1176/$11F6): VRAM word, value
    std::vector<std::pair<int, std::uint16_t>> cgram_queue_;  // CGRAM queue ($1294): color, value
    int stamp_budget_ = 10;                                   // $1170, set to 10 in the NMI
    std::vector<std::uint8_t> shown_frame_;                   // Last animation frame sent to VRAM for each channel
    std::array<std::uint16_t, 256> synced_colors_{};
    std::optional<HudAssets> hud_assets_;
};

}  // namespace evermore

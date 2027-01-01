#include "scene/map_snes.h"

#include <algorithm>
#include <utility>

#include "scene/hud.h"
#include "scene/page_snes.h"

namespace evermore {

namespace {
constexpr std::uint8_t kBg3Map = 0x08;     // BG3SC: Tilemap word $0800, 32x32 (checkpoint 21)
constexpr std::uint16_t kBg3Vofs = 0x3FF;  // Field shadow $0118
constexpr std::size_t kHudColor = 8;
// BG3 HUD box area cleared by $8F87D4 and $8F8A20 in the $7F:C800 mirror (rows 24-27, columns 3-30).
constexpr int kHudAreaRow = 24, kHudAreaRows = 4, kHudAreaCol = 3, kHudAreaCols = 28;
constexpr int kBg3Rows = 28, kBg3Cols = 32;

// The window system ($8CAED7) uses DMA to fill tile $3FE with $FF and empty tile $3FF with 0 (VRAM words
// $1FF0 and $1FF8, 16 bytes each). Windows and the empty mirror use $3FF.
void put_window_fill_tiles(std::vector<std::uint8_t>& vram) {
    constexpr std::size_t kSolidTile = 0x3FE0, kBlankTile = 0x3FF0, kTileBytes = 16;
    std::fill_n(vram.begin() + kSolidTile, kTileBytes, std::uint8_t{0xFF});
    std::fill_n(vram.begin() + kBlankTile, kTileBytes, std::uint8_t{0x00});
}
}  // namespace

MapSnes::MapSnes(Bytes rom) : rom_(rom), figures_(rom), obj_colors_(rom), text_(rom), hud_(read_hud_assets(rom)) {}

void MapSnes::new_game(const PpuState& before) {
    before_ = before;
    // OBJ colors (CGRAM 128-255), sprite characters and OAM as left by name entry. Entries that figures leave
    // untouched persist as in the original.
    std::copy(before.cgram.begin() + ObjPaletteSnes::kFirstColor, before.cgram.end(), obj_colors_.cgram.begin());
    figures_.inherit(before.vram, before.oam);
    // A new game loads HUD graphics ($CF86E6: Characters $3E9-$3FD to VRAM $3E90, colors to CGRAM 8-15) even
    // before the HUD is visible (checkpoint 21 dump).
    std::copy(hud_.chars.begin(), hud_.chars.end(), before_.vram.begin() + kBg3HudCharsByte);
    std::copy(hud_.colors.begin(), hud_.colors.end(), before_.cgram.begin() + kHudColor);
    put_window_fill_tiles(before_.vram);
    // Window tiles start at VRAM $1800. Anything the window leaves untouched persists.
    std::copy(before_.vram.begin() + kBg3MapByte + kBg3MirrorBytes, before_.vram.begin() + kBg3HudCharsByte,
              text_.vram.begin() + kBg3MapByte + kBg3MirrorBytes);
    // A new game clears the $7F:C800 mirror with empty tile $0FFF and clears the HUD box area (checkpoint 21
    // dump, writer routine still untraced). $8CB397 skips uploading rows 28-31.
    text_.fill(0, kBg3Rows, 0, kBg3Cols, kBg3BlankEntry);
    clear_hud_area();
}

void MapSnes::restore(const Field& field, evermore::span<const std::uint8_t> wram, const PpuState& base) {
    before_ = base;
    // Characters as in the dump. In addition to the map graphics slots it includes prologue text and figure
    // graphics outside FieldSnes. restore_from_wram then sets the animation channels.
    map_.emplace(field);
    map_->vram = base.vram;
    map_->restore_from_wram(field, wram);
    map_->fill(field);  // restore_from_wram leaves the tilemaps as they are.
    figures_.restore(wram, base.vram, base.oam);
    std::copy(base.cgram.begin() + ObjPaletteSnes::kFirstColor, base.cgram.end(), obj_colors_.cgram.begin());
    std::copy(base.vram.begin() + kBg3MapByte, base.vram.begin() + kBg3HudCharsByte, text_.vram.begin() + kBg3MapByte);
    layers = {base.regs.tm, base.regs.ts, base.regs.cgadsub, base.regs.cgwsel};
}

void MapSnes::load_map(const Field& field, FieldCarry carry, evermore::span<const std::uint8_t> vram_before) {
    map_.emplace(field, std::move(carry), vram_before);
}

void MapSnes::apply_loader_output() {
    // Fill CGRAM and load palettes (ObjPaletteSnes::map_load, with FieldSnes handling BG). $808E99 resets
    // sprite tables, shadows and OAM.
    if (!loader_colors_) return;
    obj_colors_.map_load(*loader_colors_);
    loader_colors_.reset();
    figures_.full_init();
}

void MapSnes::queue_colors(const std::vector<ObjColorUpload>& uploads) {
    for (const ObjColorUpload& u : uploads) obj_colors_.queue(u.first, u.colors);
}

void MapSnes::nmi() {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): map_ is set from load_map onward.
    map_->nmi();
    apply_loader_output();
    figures_.begin_frame();
    obj_colors_.nmi();
}

void MapSnes::return_from_menu(const Field& field, const PpuState& menu, std::uint16_t style) {
    // The menu state persists where the map leaves it untouched (VRAM leftovers, CGRAM). Map registers stay in
    // effect ($8EE08B).
    before_.vram = menu.vram;
    before_.cgram = menu.cgram;
    std::copy(hud_.chars.begin(), hud_.chars.end(), before_.vram.begin() + kBg3HudCharsByte);  // $8F86E6
    std::copy(hud_.colors.begin(), hud_.colors.end(), before_.cgram.begin() + kHudColor);
    text_.reset_after_menu(menu.vram);
    load_frame_style(rom_, style, text_.vram, before_.cgram);
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): map_ is set from load_map onward.
    map_->set_window_mirror(text_.mirror_rows());
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
    map_->reload(field, menu.vram);
    clear_hud_area();
}

void MapSnes::return_from_flight(std::uint16_t style) {
    constexpr std::size_t kFirstCleared = 16;  // $90CBCD
    std::fill(before_.vram.begin(), before_.vram.end(), std::uint8_t{0});
    std::fill(before_.cgram.begin() + kFirstCleared, before_.cgram.end(), std::uint16_t{0});
    obj_colors_.cgram.fill(0);
    figures_.full_init();
    SpriteSnes& sprites = figures_.sprites();
    std::fill(sprites.vram.begin(), sprites.vram.end(), std::uint8_t{0});
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): map_ is set from load_map onward.
    map_->clear_for_flight();
    layers = {0x17, 0x11, 0x42, 0x02};  // TM, TS, CGADSUB, CGWSEL from $8EE08B
    std::copy(hud_.chars.begin(), hud_.chars.end(), before_.vram.begin() + kBg3HudCharsByte);  // $8F86E6
    std::copy(hud_.colors.begin(), hud_.colors.end(), before_.cgram.begin() + kHudColor);
    // $8CAED7: Reinitialize fill tiles and frame characters. The next map builds its windows from them.
    put_window_fill_tiles(before_.vram);
    load_frame_style(rom_, style, before_.vram, before_.cgram);
    text_.reset_after_menu(before_.vram);
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access)
    map_->set_window_mirror(text_.mirror_rows());
    clear_hud_area();
}

void MapSnes::clear_hud_area() {
    text_.fill(kHudAreaRow, kHudAreaRows, kHudAreaCol, kHudAreaCols, kBg3HoleEntry);
}

void MapSnes::put_hud_box(const Field::Hud& box) {
    // $8F87D4 writes the boxes to VRAM only, leaving the mirror alone. text_.vram represents VRAM here.
    const auto entries = hud_box(hud_, box.hp, box.max_hp);
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 10; ++x)
            // NOLINTNEXTLINE(bugprone-misplaced-widening-cast): At most 29.
            text_.put_entry(box.row + y, box.col + x, entries[static_cast<std::size_t>(y * 10 + x)]);
}

void MapSnes::put_hud_frame(const Field::Hud& box) {
    const auto entries = hud_frame(hud_);
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 10; ++x)
            // NOLINTNEXTLINE(bugprone-misplaced-widening-cast): At most 29.
            text_.put_entry(box.row + y, box.col + x, entries[static_cast<std::size_t>(y * 10 + x)]);
}

void MapSnes::put_hud_hp(const Field::Hud& box) {
    // $8F911A writes seven entries from column 2 of the top row.
    const auto entries = hud_box(hud_, box.hp, box.max_hp);
    for (int x = 2; x < 9; ++x) text_.put_entry(box.row, box.col + x, entries[static_cast<std::size_t>(x)]);
}

void MapSnes::put_hud_charge(const Field::Hud& box, ChargeRow charge) {
    const auto entries = hud_charge_entries(charge);
    if (charge.is_bar()) {
        const std::size_t start = (entries[4] & 0x03FFu) * 16;
        const auto tiles = hud_charge_tiles(charge.value);
        std::copy(tiles.begin(), tiles.end(), text_.vram.begin() + static_cast<std::ptrdiff_t>(start));
    }
    for (int x = 0; x < 8; ++x) text_.put_entry(box.row + 1, box.col + 1 + x, entries[static_cast<std::size_t>(x)]);
}

void MapSnes::compose(const Field& field, std::uint8_t inidisp, const TextScreen& text,
                      evermore::span<const std::uint8_t> memory, PpuState& out) {
    // State that the scene leaves untouched persists from the previous scene (VRAM leftovers, CGRAM 0-15 except
    // text colors, registers unused on the field).
    out = before_;
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): map_ is set from load_map onward.
    map_->write(field, out);
    figures_.write(out);
    obj_colors_.write(out);
    PpuRegs& r = out.regs;
    r.tm = layers[0];
    r.ts = layers[1];
    r.cgadsub = layers[2];
    r.cgwsel = layers[3];
    r.inidisp = inidisp;
    r.bgsc[2] = kBg3Map;
    r.bg34nba = 0x00;
    r.hofs[2] = 0;
    r.vofs[2] = kBg3Vofs;
    // The color fade also sets color 0 (backdrop) when $97 starts at color 0. CGRAM 1-3 are text colors.
    out.cgram[0] = field.colors[0];
    text_.write(out, text, memory);
}

}  // namespace evermore

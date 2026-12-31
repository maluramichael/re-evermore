#include "scene/load_menu_snes.h"

#include <algorithm>

#include "scene/name_entry_snes.h"
#include "text/window_snes.h"

namespace evermore {
namespace {

// Window locations from $8DC6B1: "New Game" ($034D, VRAM word from the defaults in $8CAED7) and slots
// ($0379, $03A5, $03DD, $0409). Frames ($8DCC35 / $8DCC3F, index 4 = "New Game"): Row and height, column 1, width 30.
constexpr WindowPlacement kWin[LoadMenuState::kLines] = {
    {2, 2, 0x0C00, 0}, {7, 2, 0x0EA0, 0}, {12, 2, 0x1140, 0}, {17, 2, 0x13E0, 0}, {22, 2, 0x1680, 0}};
constexpr int kBorderRow[LoadMenuState::kLines] = {6, 11, 16, 21, 1};
constexpr int kBorderRows[LoadMenuState::kLines] = {5, 5, 5, 5, 4};

// Measured in the dump: The menu text palette arrives one frame after setup ($8DC6E1, CGRAM DMA). The cleared
// OAM shadow (all $E0) goes back into OAM at the end of setup (frame 2181). When rebuilt after "No" (menu_c),
// the confirmation sprites disappear with the fade-in (frame 2380).
constexpr int kPaletteAfter = 1;
constexpr int kOamClearAfter = 7;
constexpr int kOamClearAfterRebuild = 5;

}  // namespace

LoadMenuSnes::LoadMenuSnes(const NameEntryData& base, const LoadMenuData& data, const PpuState& start)
    : base_(base), d_(data), ppu_(start), sh_(NmiShadows::from(start.regs)) {}

void LoadMenuSnes::border(int cursor, bool selected) {
    const int i = cursor < 0 ? kSaveSlots : cursor;
    text_border(mirror_.map(), 1, kBorderRow[i], 30, kBorderRows[i], kTextMapWord, selected);
}

void LoadMenuSnes::setup(const LoadMenuState& st) {
    if (st.entry() == LoadMenuState::Entry::Title) menu_base_setup(base_, ppu_, writer_);
    menu_scroll(sh_);
    // $8DC6B1: Fill the mirror with $0FFF ($8CB3B2), five frames, five windows.
    fill_multiply(ppu_.regs, writer_, kMirrorFill);
    mirror_.fill();
    for (int c = -1; c < kSaveSlots; ++c) border(c, false);
    for (std::size_t i = 0; i < st.windows().size(); ++i) {
        text_window_tilemap(st.windows()[i], kWin[i], mirror_.map());
        text_window_upload(st.windows()[i], base_.win_pattern, kWin[i], ppu_.vram);
    }
    mirror_.upload(ppu_.vram);
    shown_cursor_ = st.cursor();
}

void LoadMenuSnes::render(const LoadMenuState& st) {
    const int f = st.frame() - 1;
    const int first = st.first_frame();
    if (f == first) setup(st);
    if (f == first + kPaletteAfter) put_palette(ppu_.cgram, 0, base_.pal_menu_text);
    const bool title = st.entry() == LoadMenuState::Entry::Title;
    if (f == first + (title ? kOamClearAfter : kOamClearAfterRebuild))
        std::fill(ppu_.oam.begin(), ppu_.oam.begin() + 512, std::uint8_t{0xE0});
    if (upload_queued_) {
        mirror_.upload(ppu_.vram);
        upload_queued_ = false;
    }
    if (f == first + st.loop_after()) {
        // $8DCA9D: Highlight the cursor frame ($8DCBF1) and upload the mirror, visible with fade-in.
        border(st.cursor(), true);
        mirror_.upload(ppu_.vram);
    } else if (st.cursor() != shown_cursor_) {
        // $8DCC13 restores the old frame. $8DCBF1 highlights the new one. The mirror uploads in the next NMI.
        border(shown_cursor_, false);
        border(st.cursor(), true);
        upload_queued_ = true;
    }
    shown_cursor_ = st.cursor();
    if (st.flash_step() > 0)
        writer_.write(ppu_.regs, 0x2106, kMosaicFlash[static_cast<std::size_t>(st.flash_step() - 1)]);
    sh_.inidisp = st.blank() ? std::uint8_t{0x8F} : static_cast<std::uint8_t>(st.brightness());
    if (f >= first + 1) sh_.write(ppu_.regs, writer_);
}

}  // namespace evermore

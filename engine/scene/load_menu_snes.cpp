#include "scene/load_menu_snes.h"

#include <algorithm>

#include "scene/name_entry_snes.h"
#include "text/window_snes.h"

namespace evermore {
namespace {

// Fensterlagen aus $8DC6B1: "New Game" ($034D, VRAM-Wort aus den Vorgaben von $8CAED7) und die Plätze ($0379,
// $03A5, $03DD, $0409). Rahmen ($8DCC35 / $8DCC3F, Index 4 = "New Game"): Zeile und Höhe, Spalte 1, Breite 30.
constexpr WindowPlacement kWin[LoadMenuState::kLines] = {
    {2, 2, 0x0C00, 0}, {7, 2, 0x0EA0, 0}, {12, 2, 0x1140, 0}, {17, 2, 0x13E0, 0}, {22, 2, 0x1680, 0}};
constexpr int kBorderRow[LoadMenuState::kLines] = {6, 11, 16, 21, 1};
constexpr int kBorderRows[LoadMenuState::kLines] = {5, 5, 5, 5, 4};

// Am Abzug gemessen: die Textpalette des Menüs kommt ein Bild nach dem Aufbau ($8DC6E1, CGRAM-DMA), der geleerte
// OAM-Schatten (alles $E0) geht am Ende des Aufbaus wieder ins OAM (Bild 2181).
// Neu aufgebaut nach "No" (menu_c): die Sprites der Ladefrage verschwinden mit dem Einblenden (Bild 2380).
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
    // $8DC6B1: Spiegel mit $0FFF ($8CB3B2), fünf Rahmen, fünf Fenster.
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
        // $8DCA9D: Rahmen des Cursors hervorheben ($8DCBF1), Spiegel hochladen, sichtbar mit dem Einblenden.
        border(st.cursor(), true);
        mirror_.upload(ppu_.vram);
    } else if (st.cursor() != shown_cursor_) {
        // $8DCC13 alter Rahmen zurück, $8DCBF1 neuer hervorgehoben; der Spiegel geht im nächsten NMI hoch.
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

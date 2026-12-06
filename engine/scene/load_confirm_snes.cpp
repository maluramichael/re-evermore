#include "scene/load_confirm_snes.h"

#include <algorithm>

#include "scene/name_entry_snes.h"
#include "text/window_snes.h"

namespace evermore {
namespace {

// Fensterlagen aus $8DD628 in der Reihenfolge von LoadConfirmState::Win.
constexpr WindowPlacement kWin[LoadConfirmState::kWins] = {
    {1, 2, 0x1230, 0},  {7, 5, 0x0C00, 0},  {7, 9, 0x0CA0, 0}, {14, 5, 0x0DE0, 0}, {14, 9, 0x0E80, 0},
    {19, 9, 0x0FC0, 0}, {7, 24, 0x1140, 0}, {5, 2, 0x13E0, 0}, {12, 2, 0x14D0, 0},
};

// $8DDBCC: OBJ-Paletten der Zeilen 0 bis 2 (Bank $90), Zeile 3 für den Hund.
constexpr std::uint16_t kObjPalettes[3] = {0xAA70, 0xAAD0, 0xAD10};

// Zeichenaufträge je Bild ($8DDC80, $8DDCE5, $8DDD48): Metasprite, Anker, Attribut.
constexpr std::uint32_t kBoyPortrait = 0xCB0165;
constexpr std::uint32_t kIcons[4] = {0xD146CA, 0xD146D1, 0xD146D8, 0xD146DF};
constexpr std::uint32_t kCursor = 0xCD3CBE;
constexpr std::uint16_t kCursorY[2] = {0x37, 0x4B};  // $8DDD6A: Ja, Nein

}  // namespace

LoadConfirmSnes::LoadConfirmSnes(const NameEntryData& base, const LoadConfirmData& data,
                                 std::span<const std::uint8_t> rom, const PpuState& start)
    : base_(base), d_(data), ppu_(start), sh_(NmiShadows::from(start.regs)), sprites_(rom), palettes_(rom) {
    sprites_.full_init();  // ohne restore_sprites: leere Platzlisten wie nach dem Einschalten
    sprites_.vram = start.vram;
    sprites_.oam = start.oam;
    std::copy(start.cgram.begin() + ObjPaletteSnes::kFirstColor, start.cgram.end(), palettes_.cgram.begin());
}

void LoadConfirmSnes::setup(const LoadConfirmState& st) {
    // $8CB3B2 (vom Aufrufer), $8DD628: Textpalette, ein Rahmen, neun Fenster. Die Rollschatten stehen noch vom
    // Menübild ($8CBB0A, vofs $FFFF); in den Registern steht davon nur der 10-Bit-Rest, die Schreibzwischenspeicher
    // brauchen den vollen Wert.
    menu_scroll(sh_);
    fill_multiply(ppu_.regs, writer_, kMirrorFill);
    put_palette(ppu_.cgram, 0, base_.pal_menu_text);
    TilemapMirror mirror;
    mirror.fill();
    text_border(mirror.map(), 1, 4, 17, 22);
    for (std::size_t i = 0; i < st.windows().size(); ++i) {
        text_window_tilemap(st.windows()[i], kWin[i], mirror.map());
        text_window_upload(st.windows()[i], base_.win_pattern, kWin[i], ppu_.vram);
    }
    mirror.upload(ppu_.vram);
}

void LoadConfirmSnes::draw_sprites(const LoadConfirmState& st) {
    const int form = st.summary().dog_form / 2;
    const std::uint32_t dog =
        form >= 0 && form < LoadConfirmData::kDogForms ? d_.dog_metasprite[static_cast<std::size_t>(form)] : 0;
    sprites_.begin_frame();
    sprites_.compose({0x1A, 0x58, 0x34, 0xCE, kBoyPortrait});
    if (dog) sprites_.compose({0x1A, 0x8C, 0x36, 0xCE, dog});
    for (std::size_t i = 0; i < 4; ++i)
        sprites_.compose({0x2C, static_cast<std::uint16_t>(0x9A + 12 * i), 0x32, 0xCE, kIcons[i]});
    sprites_.compose({0xB7, kCursorY[st.on_no() ? 1 : 0], 0x30, 0xCE, kCursor});
    sprites_.finalize();
}

void LoadConfirmSnes::render(const LoadConfirmState& st) {
    const int f = st.frame() - 1;
    const int first = st.first_frame();
    if (f == first) setup(st);
    // Die vierte Palette (Hund) kommt im Original erst einen NMI später an als die ersten drei (am Abzug gemessen).
    if (f == first + LoadConfirmState::kFadeAfter)
        for (int row = 0; row < 3; ++row) palettes_.load(row, kObjPalettes[row], false);
    if (f == first + LoadConfirmState::kLoopAfter) {
        const int form = st.summary().dog_form / 2;
        if (form >= 0 && form < LoadConfirmData::kDogForms && d_.dog_palette[static_cast<std::size_t>(form)])
            palettes_.load(3, d_.dog_palette[static_cast<std::size_t>(form)], false);
    }
    if (st.looping()) draw_sprites(st);
    sprites_.nmi();
    palettes_.nmi();
    sprites_.write(ppu_);
    palettes_.write(ppu_);
    sh_.inidisp = st.blank() ? std::uint8_t{0x8F} : static_cast<std::uint8_t>(st.brightness());
    if (f >= first + 1) sh_.write(ppu_.regs, writer_);
}

}  // namespace evermore

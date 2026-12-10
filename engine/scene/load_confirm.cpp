#include "scene/load_confirm.h"

#include "scene/load_menu.h"
#include "text/language.h"
#include "text/rom_read.h"

namespace evermore {
namespace {

constexpr std::uint32_t kTitleText = 0xC52200;  // vom Aufrufer $8DCB64 übergeben
constexpr std::uint32_t kLabelText = 0xC5223A;
constexpr std::uint32_t kYesNoText = 0xC52247;
constexpr std::uint32_t kDogMetasprites = 0x8DDCD0;
constexpr std::uint32_t kDogPalettes = 0x8DDC72;

struct WinShape {
    int width, height, top, line_gap, space;
};
// Fensterstrukturen aus $8DD628 (am WRAM-Abzug abgelesen): $046D, $034D, $0379, $03A5, $03DD, $0409, $0435, $0499,
// $04C5.
constexpr WinShape kShape[LoadConfirmState::kWins] = {
    {18, 3, 7, 1, 4}, {4, 5, 0, 0, 3}, {8, 5, 0, 0, 3},  {4, 5, 0, 0, 3},  {8, 5, 0, 0, 3},
    {8, 6, 0, 0, 3},  {5, 6, 0, 8, 3}, {15, 2, 0, 8, 3}, {15, 2, 0, 8, 3},
};

// Zahl wie $80B21F und Zeilenwechsel wie $8CA761 mit 0x0A.
void number_line(TextWindow& w, const Font& f, std::uint32_t n, bool newline) {
    text_draw(w, f, with_zero(menu_number(n)));
    if (newline) text_newline(w, f);
}

}  // namespace

LoadConfirmData extract_load_confirm(Bytes rom) {
    LoadConfirmData d;
    d.title = rom_cstr(rom, rom_offset(kTitleText), true);
    d.labels = rom_cstr(rom, rom_offset(kLabelText), true);
    d.yes_no = rom_cstr(rom, rom_offset(kYesNoText), true);
    for (std::size_t i = 0; i < LoadConfirmData::kDogForms; ++i) {
        const std::size_t ms = rom_offset(kDogMetasprites) + 3 * i;
        d.dog_metasprite[i] = rom_u16(rom, ms) | static_cast<std::uint32_t>(rom_u8(rom, ms + 2)) << 16;
        d.dog_palette[i] = rom_u16(rom, rom_offset(kDogPalettes) + 2 * i);
    }
    return d;
}

ConfirmSummary confirm_summary(const Sram& sram, int slot) {
    ConfirmSummary s;
    const SaveSlot d = sram.slot(slot);
    s.boy = d.boy();
    s.dog = d.dog();
    s.boy_level = d.u16(0x09D);
    s.boy_exp = d.u24(0x09A);
    s.boy_hp = d.u16(0x06E);
    s.dog_level = d.u16(0x0DE);
    s.dog_exp = d.u24(0x0DB);
    s.dog_hp = d.u16(0x0AF);
    for (std::size_t i = 0; i < s.money.size(); ++i) s.money[i] = d.u24(0x0FC + 3 * i);
    s.dog_form = static_cast<int>(d.u16(0x2E7));
    s.map = static_cast<int>(d.u16(0x111));
    return s;
}

LoadConfirmState::LoadConfirmState(const NameEntryData& base, const LoadConfirmData& data, const Sram& sram, int slot,
                                   int first_frame)
    : frame_(first_frame), first_(first_frame), slot_(slot), sum_(confirm_summary(sram, slot)) {
    build_windows(base, data);
}

void LoadConfirmState::build_windows(const NameEntryData& base, const LoadConfirmData& d) {
    const Font& f = base.font;
    for (std::size_t i = 0; i < windows_.size(); ++i) {
        const WinShape& s = kShape[i];
        windows_[i] = menu_window(s.width, s.height, s.top, s.line_gap);
        windows_[i].space = s.space;
    }
    for (Win w : {Win::BoyNumbers, Win::DogNumbers, Win::Money}) win(w).flags |= kTextRight;  // TSB $20 ($8DD9F1)
    text_draw(win(Win::Title), f, localized(d.title, kTitleText));
    text_draw(win(Win::YesNo), f, localized(d.yes_no, kYesNoText));
    text_draw(win(Win::BoyLabels), f, localized(d.labels, kLabelText));
    text_draw(win(Win::DogLabels), f, localized(d.labels, kLabelText));
    text_draw(win(Win::BoyName), f, with_zero(sum_.boy));
    number_line(win(Win::BoyNumbers), f, sum_.boy_level, true);
    number_line(win(Win::BoyNumbers), f, sum_.boy_exp, true);
    number_line(win(Win::BoyNumbers), f, sum_.boy_hp, false);
    text_draw(win(Win::DogName), f, with_zero(sum_.dog));
    number_line(win(Win::DogNumbers), f, sum_.dog_level, true);
    number_line(win(Win::DogNumbers), f, sum_.dog_exp, true);
    number_line(win(Win::DogNumbers), f, sum_.dog_hp, false);
    for (std::uint32_t m : sum_.money) number_line(win(Win::Money), f, m, true);
}

void LoadConfirmState::step(std::uint16_t buttons) {
    const int f = frame_;
    sound_ = 0;
    // Die Joypad-Abfrage im NMI am Ende des vorigen Bildes führt $0104 nach; die Schleife holt ab, was anliegt.
    latch_.update(pending_);
    pending_ = buttons;
    if (f == first_ + kFadeAfter) fade_in_ = 0;  // $0B83 = $800F: Einblenden ab Helligkeit 0
    if (f > first_ + kLoopAfter && choice_ == Choice::None) {
        const std::uint16_t act = latch_.take(kPadDirections | Pad::B | Pad::Y);  // $0104 & $CF00, TRB $0104
        if (act & kPadDirections) {
            no_ = !no_;
            sound_ = 0x03;
        } else if (pressed(act, Pad::B)) {
            choice_ = no_ ? Choice::No : Choice::Yes;
            if (!no_) sound_ = 0x12;
        } else if (pressed(act, Pad::Y)) {
            choice_ = Choice::No;
        }
        if (choice_ != Choice::None) chosen_at_ = f;
    }
    if (fade_in_ >= 0 && fade_in_ <= 15) {
        brightness_ = fade_in_++;
        blank_ = false;
    }
    // Ausblenden nach der Wahl wie im Lademenü ($8EE53B): 14 bis 1, dann schwarz (Orakel menu_c/menu_d: Taste in
    // Bild B, ausgewertet in B+1, Helligkeit 14 in B+4, schwarz ab B+18).
    if (chosen_at_ >= 0 && f >= chosen_at_ + 2) {
        brightness_ = 14 - (f - chosen_at_ - 2);
        blank_ = brightness_ < 1;
        if (f == chosen_at_ + 17) done_ = true;
    }
    ++frame_;
}

}  // namespace evermore

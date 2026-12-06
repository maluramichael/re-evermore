#include "scene/load_menu.h"

#include <string>

#include "text/rom_read.h"

namespace evermore {
namespace {

constexpr std::uint32_t kMenuTextPalette = 0xC42524;  // $8DC6E1
constexpr std::uint32_t kNewGameText = 0xC521F7;
constexpr std::uint32_t kEmptyText = 0xC521F1;
constexpr std::uint32_t kLvText = 0xC521E1;
constexpr std::uint32_t kHpText = 0xC521E6;
constexpr std::uint32_t kExpText = 0xC521EB;

std::vector<std::uint8_t> terminated(std::vector<std::uint8_t> s) {
    s.push_back(0);
    return s;
}

}  // namespace

LoadMenuData extract_load_menu(Bytes rom) {
    LoadMenuData d;
    d.pal_text = rom_bytes(rom, rom_offset(kMenuTextPalette), 8);
    d.new_game = rom_cstr(rom, rom_offset(kNewGameText), true);
    d.empty = rom_cstr(rom, rom_offset(kEmptyText), true);
    d.lv = rom_cstr(rom, rom_offset(kLvText), true);
    d.hp = rom_cstr(rom, rom_offset(kHpText), true);
    d.exp = rom_cstr(rom, rom_offset(kExpText), true);
    return d;
}

std::vector<std::uint8_t> menu_number(std::uint32_t n) {
    const std::string digits = std::to_string(n);
    std::vector<std::uint8_t> out;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (i && (digits.size() - i) % 3 == 0) out.push_back(',');
        out.push_back(static_cast<std::uint8_t>(digits[i]));
    }
    return out;
}

SlotSummary slot_summary(const Sram& sram, int k) {
    SlotSummary s;
    s.valid = sram.slot_valid(k);
    if (!s.valid) return s;
    const SaveSlot slot = sram.slot(k);
    auto byte = [&](std::size_t off) { return static_cast<std::uint32_t>(slot.data[off - 2]); };
    s.location = slot.location();
    s.boy = slot.boy();
    s.level = byte(0x09D) | byte(0x09E) << 8;
    s.hp = byte(0x06E) | byte(0x06F) << 8;
    s.exp = byte(0x09A) | byte(0x09B) << 8 | byte(0x09C) << 16;
    return s;
}

LoadMenuState::LoadMenuState(const NameEntryData& base, const LoadMenuData& data, const Sram& sram, int first_frame,
                             Entry entry, int cursor)
    : frame_(first_frame),
      first_(first_frame),
      entry_(entry),
      cursor_(cursor == kKeepCursor ? sram.last_slot() : cursor) {  // $808B73: $0B3B = $306001 & 7
    build_windows(base, data, sram);
}

void LoadMenuState::build_windows(const NameEntryData& base, const LoadMenuData& d, const Sram& sram) {
    // $8DC6B1: "New Game" zentriert ($035F = $10), Plätze mit Zeilenabstand -1. Ein gültiger Platz ($8DC993): Ort,
    // bei x = $70 "LV: " und LV, bei x = $A8 "HP: " und HP, neue Zeile ($8DCA1F: A = $0A, JSL $8CA761), Name des
    // Jungen, bei x = $70 "Exp: " und Exp. Ein leerer: "Empty" in Farbe 3.
    const Font& f = base.font;
    windows_[0] = menu_window(28, 2, 3, 0);
    windows_[0].flags |= kTextCenter;
    text_draw(windows_[0], f, d.new_game);
    for (int k = 0; k < kSaveSlots; ++k) {
        TextWindow& w = windows_[static_cast<std::size_t>(k) + 1];
        w = menu_window(28, 3, 0, -1);
        const SlotSummary s = slot_summary(sram, k);
        valid_[static_cast<std::size_t>(k)] = s.valid;
        if (!s.valid) {
            w.flags |= kTextColor3;
            text_draw(w, f, d.empty);
            w.flags &= ~kTextColor3;
            continue;
        }
        text_draw(w, f, terminated(s.location));
        w.x = 0x70;
        text_draw(w, f, d.lv);
        text_draw(w, f, terminated(menu_number(s.level)));
        w.x = 0xA8;
        text_draw(w, f, d.hp);
        text_draw(w, f, terminated(menu_number(s.hp)));
        text_newline(w, f);
        text_draw(w, f, terminated(s.boy));
        w.x = 0x70;
        text_draw(w, f, d.exp);
        text_draw(w, f, terminated(menu_number(s.exp)));
    }
}

void LoadMenuState::handle(std::uint16_t act) {
    const bool back = pressed(act, Pad::Up) || pressed(act, Pad::Left);  // vor runter/rechts geprüft ($8DCAC7)
    const bool ahead = pressed(act, Pad::Down) || pressed(act, Pad::Right);
    if (back || ahead) {
        if (back)
            cursor_ = cursor_ == 0 ? -1 : cursor_ < 0 ? kSaveSlots - 1 : cursor_ - 1;
        else
            cursor_ = cursor_ < 0 ? 0 : cursor_ == kSaveSlots - 1 ? -1 : cursor_ + 1;
        sound_ = 0x03;
    } else if (pressed(act, Pad::B)) {
        sound_ = 0x12;
        if (cursor_ >= 0 && !valid_[static_cast<std::size_t>(cursor_)]) {
            flash_step_ = 1;  // $8CBF53 schreibt den ersten Schritt noch in diesem Bild
            flash_next_ = 2;
        } else {
            choice_ = cursor_ < 0 ? Choice::NewGame : Choice::Load;
            chosen_at_ = frame_;
        }
    }
}

void LoadMenuState::step_brightness(int f) {
    // Einblenden 1 pro Bild bis 15; nach der Wahl ($8EE53B) ab dem dritten Bild 14 bis 1, dann Zwangsaustastung,
    // im Bild danach übernimmt die nächste Szene.
    if (fade_in_ > 0 && fade_in_ <= 15) {
        brightness_ = fade_in_++;
        blank_ = false;
    }
    if (chosen_at_ >= 0 && f >= chosen_at_ + 3) {
        brightness_ = 14 - (f - chosen_at_ - 3);
        blank_ = brightness_ < 1;
        if (f == chosen_at_ + 18) done_ = true;
    }
}

void LoadMenuState::step(std::uint16_t buttons) {
    const int f = frame_;
    sound_ = 0;
    flash_step_ = 0;
    if (f == first_ + loop_after()) {
        fade_in_ = 1;  // $808C5B Einblenden, dann $8DCA9D
        loop_on_ = true;
    } else if (flash_next_ > 0) {
        flash_step_ = flash_next_;
        flash_next_ = flash_next_ < kMenuFlashSteps ? flash_next_ + 1 : 0;
    } else if (loop_on_ && choice_ == Choice::None) {
        handle(repeat_.update(buttons));
    }
    step_brightness(f);
    ++frame_;
}

}  // namespace evermore

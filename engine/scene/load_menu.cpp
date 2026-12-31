#include "scene/load_menu.h"

#include <string>

#include "text/language.h"
#include "text/number.h"
#include "text/rom_read.h"
#include "world/room.h"

namespace evermore {
namespace {

constexpr std::uint32_t kNewGameText = 0xC521F7;

}  // namespace

LoadMenuData extract_load_menu(Bytes rom) {
    LoadMenuData d;
    d.new_game = rom_cstr(rom, rom_offset(kNewGameText), true);
    d.empty = rom_cstr(rom, rom_offset(kEmptyText), true);
    d.lv = rom_cstr(rom, rom_offset(kLvText), true);
    d.hp = rom_cstr(rom, rom_offset(kHpText), true);
    d.exp = rom_cstr(rom, rom_offset(kExpText), true);
    return d;
}

std::vector<std::uint8_t> with_zero(std::vector<std::uint8_t> s) {
    s.push_back(0);
    return s;
}

std::vector<std::uint8_t> menu_number(std::uint32_t n) {
    const std::string text = game_number(n);
    return {text.begin(), text.end()};
}

SlotSummary slot_summary(const Sram& sram, int k) {
    SlotSummary s;
    if (!sram.slot_valid(k)) return s;
    const SaveSlot slot = sram.slot(k);
    s.map = static_cast<int>(slot.u16(0x111));
    s.valid = s.map < kRoomCount;
    if (!s.valid) return s;
    s.location = slot.location();
    s.boy = slot.boy();
    s.level = slot.u16(0x09D);
    s.hp = slot.u16(0x06E);
    s.exp = slot.u24(0x09A);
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
    // $8DC6B1: "New Game" centered ($035F = $10), slot lines spaced at -1. A valid slot ($8DC993) shows the location,
    // "LV: " and LV at x = $70, "HP: " and HP at x = $A8, a line break ($8DCA1F: A = $0A, JSL $8CA761), the boy's name,
    // and "Exp: " and Exp at x = $70. An empty slot shows "Empty" in color 3.
    const Font& f = base.font;
    windows_[0] = menu_window(28, 2, 3, 0);
    windows_[0].flags |= kTextCenter;
    text_draw(windows_[0], f, localized(d.new_game, kNewGameText));
    for (int k = 0; k < kSaveSlots; ++k) {
        TextWindow& w = windows_[static_cast<std::size_t>(k) + 1];
        w = menu_window(28, 3, 0, -1);
        const SlotSummary s = slot_summary(sram, k);
        valid_[static_cast<std::size_t>(k)] = s.valid;
        if (!s.valid) {
            w.flags |= kTextColor3;
            text_draw(w, f, localized(d.empty, kEmptyText));
            w.flags &= ~kTextColor3;
            continue;
        }
        text_draw(w, f, with_zero(s.location));
        w.x = 0x70;
        text_draw(w, f, localized(d.lv, kLvText));
        text_draw(w, f, with_zero(menu_number(s.level)));
        w.x = 0xA8;
        text_draw(w, f, localized(d.hp, kHpText));
        text_draw(w, f, with_zero(menu_number(s.hp)));
        text_newline(w, f);
        text_draw(w, f, with_zero(s.boy));
        w.x = 0x70;
        text_draw(w, f, localized(d.exp, kExpText));
        text_draw(w, f, with_zero(menu_number(s.exp)));
    }
}

void LoadMenuState::handle(std::uint16_t act) {
    const bool back = pressed(act, Pad::Up) || pressed(act, Pad::Left);  // Checked before Down/Right ($8DCAC7)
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
            flash_step_ = 1;  // $8CBF53 writes the first step in this same frame.
            flash_next_ = 2;
        } else {
            choice_ = cursor_ < 0 ? Choice::NewGame : Choice::Load;
            chosen_at_ = frame_;
        }
    }
}

void LoadMenuState::step_brightness(int f) {
    // Fade in by 1 per frame through 15. After choosing ($8EE53B), run 14 through 1 starting on the third frame,
    // then force blank. The next scene takes over one frame later.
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
        fade_in_ = 1;  // $808C5B fade-in, then $8DCA9D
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

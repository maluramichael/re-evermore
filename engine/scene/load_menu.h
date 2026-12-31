#pragma once
// Load menu (Slice 1, step S3, docs/plan.md): Shown after START on the title screen with at least one valid
// save. One "New Game" line and four slots (empty: "Empty", otherwise location, boy's name, LV, HP, Exp).
//
// Derived from the game code (secret-of-evermore-re docs/save.md, "Title with a valid save" section):
//   $808C2A  Title with a save: $808CAD (same base as name entry), sound setting, $8DC6B1 (text palette
//            $C4:2524, five windows, five frames, text), music, fade-in, $8DCA9D
//   $8DCA9D  Loop: Cursor $0B3B (-1 "New Game", 0/2/4/6 slot * 2, initial $306001 & 7 from $808B73).
//            Button repeat $808838 (mask $9F00): Up/Left moves back, Down/Right moves forward, wrapping over
//            all five lines including empty slots. B on "New Game" fades out and builds name entry ($8D8000).
//            An empty slot blinks ($8CBF53, mosaic). A valid slot fades out to "Load this game?" ($8DD628,
//            not yet implemented here).
//
// Logical state (lines, cursor, blink, brightness, choice) for the SNES renderer in scene/load_menu_snes.h.
// The game processes buttons in the same blanking interval as the poll. Pass the current frame's buttons
// to step(buttons).
#include <array>
#include <cstdint>
#include <vector>

#include "codec/codecs.h"
#include "save/sram.h"
#include "scene/name_entry.h"
#include "scene/pad.h"
#include "text/window.h"

namespace evermore {

// Slot text shared with the save menu.
constexpr std::uint32_t kEmptyText = 0xC521F1, kLvText = 0xC521E1, kHpText = 0xC521E6, kExpText = 0xC521EB;

struct LoadMenuData {
    std::vector<std::uint8_t> new_game;  // $C5:21F7 "New Game"
    std::vector<std::uint8_t> empty;     // $C5:21F1 "Empty"
    std::vector<std::uint8_t> lv;        // $C5:21E1 "LV: "
    std::vector<std::uint8_t> hp;        // $C5:21E6 "HP: "
    std::vector<std::uint8_t> exp;       // $C5:21EB "Exp: "
};

LoadMenuData extract_load_menu(Bytes rom);

// Text terminated with 0, as expected by the typesetter.
std::vector<std::uint8_t> with_zero(std::vector<std::uint8_t> s);

// $80B21F: Decimal text with a comma every three digits ("67,890"), with 0 formatted as "0".
std::vector<std::uint8_t> menu_number(std::uint32_t n);

// Menu details for a valid slot (slot +$09D LV, +$06E HP, +$09A Exp in three bytes). A slot with a missing
// map (+$111) counts as empty. The original tries to load it and crashes. Here the screen would stay black.
struct SlotSummary {
    bool valid = false;
    std::vector<std::uint8_t> location, boy;
    std::uint32_t level = 0, hp = 0, exp = 0;
    int map = 0;
};
SlotSummary slot_summary(const Sram& sram, int k);

class LoadMenuState {
public:
    enum class Choice : std::uint8_t { None, NewGame, Load };
    static constexpr int kLines = 1 + kSaveSlots;  // "New Game" and the slots
    // Entry from the title ($808C2A, base $808CAD, music) or rebuild after "No" on load confirmation
    // ($8DCB81: $8CB3B2, $8DC6B1, without base setup or music, with the cursor staying on the slot).
    enum class Entry : std::uint8_t { Title, Rebuild };
    // Timing measured against the oracle (menu_a, menu_c): Frames from setup to the start of the loop.
    static constexpr int kLoopAfter = 93;
    static constexpr int kLoopAfterRebuild = 5;
    static constexpr int kKeepCursor = -2;

    // cursor: kKeepCursor takes the last used slot from SRAM ($808B73). Otherwise -1 through 3.
    LoadMenuState(const NameEntryData& base, const LoadMenuData& data, const Sram& sram, int first_frame,
                  Entry entry = Entry::Title, int cursor = kKeepCursor);
    Entry entry() const { return entry_; }
    int loop_after() const { return entry_ == Entry::Title ? kLoopAfter : kLoopAfterRebuild; }
    void step(std::uint16_t buttons);

    int frame() const { return frame_; }
    int first_frame() const { return first_; }
    bool loop_started() const { return loop_on_; }
    // Window contents: 0 "New Game", 1-4 the slots.
    const std::array<TextWindow, kLines>& windows() const { return windows_; }
    int cursor() const { return cursor_; }          // -1 "New Game", otherwise slot 0-3
    int flash_step() const { return flash_step_; }  // Mosaic blink 1-10, 0 = off
    int brightness() const { return brightness_; }
    bool blank() const { return blank_; }
    // Done after fade-out. At frame(), name entry (Choice::NewGame, NameEntryState::From::LoadMenu) or load
    // confirmation (Choice::Load, not yet implemented) takes over.
    bool done() const { return done_; }
    Choice choice() const { return choice_; }
    int sound() const { return sound_; }

private:
    void build_windows(const NameEntryData& base, const LoadMenuData& d, const Sram& sram);
    void handle(std::uint16_t act);
    void step_brightness(int f);

    int frame_ = 0;
    int first_ = 0;
    Entry entry_ = Entry::Title;
    std::array<TextWindow, kLines> windows_;
    std::array<bool, kSaveSlots> valid_{};
    int cursor_ = 0;
    KeyRepeat repeat_{kPadDirections | Pad::B | Pad::Start};  // $9F00
    bool loop_on_ = false;
    int fade_in_ = 0;
    int flash_step_ = 0;
    int flash_next_ = 0;
    int chosen_at_ = -1;
    int brightness_ = 0;
    bool blank_ = true;
    Choice choice_ = Choice::None;
    bool done_ = false;
    int sound_ = 0;
};

}  // namespace evermore

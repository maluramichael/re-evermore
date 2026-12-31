#pragma once
// "Load this game?" confirmation (Slice 1, step S3), after B on a valid load menu slot. Shows the boy's and
// dog's names, LV, Exp and HP, the four currencies, sprite portraits and icons, and Yes/No.
//
// Derived from the game code (secret-of-evermore-re docs/save.md):
//   $8DCB5C  Fade out ($8EE53B), clear the mirror ($8CB3B2), $8DD628 with $C5:2200, fade in, $8DDBCC
//   $8DD628  Nine windows and one frame (1, 4, 17x22). Text: Title, "Lv:/Exp:/HP:" twice, "Yes/No", names,
//            right-aligned boy LV ($09D), Exp ($09A, 3 bytes), HP ($06E), dog LV ($0DE), Exp ($0DB), HP ($0AF),
//            and currencies ($0FC, $0FF, $102, $105, 3 bytes each). Line breaks go through $8CA761.
//   $8DDBCC  Palettes ($90CFDB: $AA70, $AAD0, $AD10, dog by form from $8DDC72). Each frame draws portraits
//            ($8DDC80: boy $CB:0165, dog from $8DDCD0), icons ($8DDCE5, $D1:46CA ...), cursor ($8DDD48,
//            $CD:3CBE), then reads $0104 & $CF00. Direction toggles Yes/No ($0D0F, sound 3), B on Yes loads
//            (sound $12, carry set), and B on No or Y returns to the menu.
// Logical state here, with rendering in scene/load_confirm_snes.h. As in name entry, buttons are processed
// on the following frame.
#include <array>
#include <cstdint>
#include <vector>

#include "codec/codecs.h"
#include "save/sram.h"
#include "scene/name_entry.h"
#include "scene/pad.h"
#include "text/window.h"

namespace evermore {

struct LoadConfirmData {
    std::vector<std::uint8_t> title;   // $C5:2200 "Load this game?"
    std::vector<std::uint8_t> labels;  // $C5:223A "Lv:\nExp:\nHP:"
    std::vector<std::uint8_t> yes_no;  // $C5:2247 "Yes\nNo"
    // Dog by form / 2: Metasprite ($8DDCD0, 3 bytes) and OBJ palette ($8DDC72, word in bank $90). 0 = none.
    static constexpr int kDogForms = 7;
    std::array<std::uint32_t, kDogForms> dog_metasprite{};
    std::array<std::uint16_t, kDogForms> dog_palette{};
};
LoadConfirmData extract_load_confirm(Bytes rom);

// Slot details shown in the load confirmation.
struct ConfirmSummary {
    std::vector<std::uint8_t> boy, dog;
    std::uint32_t boy_level = 0, boy_exp = 0, boy_hp = 0;
    std::uint32_t dog_level = 0, dog_exp = 0, dog_hp = 0;
    std::array<std::uint32_t, 4> money{};
    int dog_form = 0;  // Slot +$2E7 (dog form, even values)
    int map = 0;       // Slot +$111 ($0ADB, saved map)
};
ConfirmSummary confirm_summary(const Sram& sram, int slot);

class LoadConfirmState {
public:
    enum class Choice : std::uint8_t { None, Yes, No };
    // Window contents: Title, boy and dog labels and numbers, currencies, Yes/No, names.
    enum Win : std::uint8_t {
        Title,
        BoyLabels,
        BoyNumbers,
        DogLabels,
        DogNumbers,
        Money,
        YesNo,
        BoyName,
        DogName,
        kWins
    };
    // Timing measured against the oracle (menu_b): Fade-in and initial palettes kFadeAfter frames after setup,
    // loop one frame later.
    static constexpr int kFadeAfter = 3;
    static constexpr int kLoopAfter = 4;

    LoadConfirmState(const NameEntryData& base, const LoadConfirmData& data, const Sram& sram, int slot,
                     int first_frame);
    void step(std::uint16_t buttons);

    int frame() const { return frame_; }
    int first_frame() const { return first_; }
    int slot() const { return slot_; }
    const ConfirmSummary& summary() const { return sum_; }
    const std::array<TextWindow, kWins>& windows() const { return windows_; }
    bool looping() const { return frame_ - 1 >= first_ + kLoopAfter && choice_ == Choice::None; }
    // Done: One frame after the first black frame of the fade-out, so the sequence still shows it.
    bool done() const { return done_; }
    bool on_no() const { return no_; }
    int brightness() const { return brightness_; }
    bool blank() const { return blank_; }
    Choice choice() const { return choice_; }
    int sound() const { return sound_; }

private:
    void build_windows(const NameEntryData& base, const LoadConfirmData& d);
    TextWindow& win(Win w) { return windows_[static_cast<std::size_t>(w)]; }

    int frame_ = 0, first_ = 0, slot_ = 0;
    ConfirmSummary sum_;
    std::array<TextWindow, kWins> windows_;
    bool no_ = false;  // $0D0F = 2
    int fade_in_ = -1;
    int brightness_ = 0;
    bool blank_ = true;
    Choice choice_ = Choice::None;
    int chosen_at_ = -1;
    bool done_ = false;
    int sound_ = 0;
    PadLatch latch_;
    std::uint16_t pending_ = 0;  // Polled in the previous frame. The NMI read puts it in $0104.
};

}  // namespace evermore

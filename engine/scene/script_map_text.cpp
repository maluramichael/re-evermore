// Script text windows on the map (scene/script_map.h): open, write text with pauses and button waits ($8CA198), and
// close. The window structure lives in VM memory (script/text_box.h). SNES output builds the tilemap
// (scene/text_screen_snes).
#include <string>
#include <utility>

#include "scene/pad.h"
#include "scene/script_map.h"
#include "script/main_loop.h"
#include "script/text_box.h"
#include "text/dialogue.h"

namespace evermore {

using script::u16;

namespace {

// Buttons that end pauses and waits in text ($8CA5EF, $8CA608).
constexpr std::uint16_t kConfirmButtons = Pad::B | Pad::Y | Pad::Start | Pad::A | Pad::X;
constexpr std::uint16_t kChoiceCount = 0x061F;  // Number of answers until one is chosen

// $8CB2F2: width * height * 16 bytes of tiles, one frame per full block of $800 bytes.
int window_clear_frames(int width, int height) {
    return (width * height * 16) >> 11;
}

}  // namespace

void ScriptMap::sync_text_from_vm(ScriptWindow& w) {
    using namespace script;
    const auto f = [this, &w](std::uint16_t field) { return static_cast<std::int16_t>(vm_.r16(w.record + field)); };
    w.content.x = f(kTextX);
    w.content.y = f(kTextY);
    w.content.space = f(kTextSpace);
    w.content.spacing = f(kTextSpacing);
    w.content.line_gap = f(kTextGap);
    w.content.margin = f(kTextMargin);
    w.content.top = f(kTextTop);
    w.content.flags = vm_.r16(w.record + kTextFlags);
    w.content.width = f(kTextWidth);
    w.content.height = f(kTextHeight);
}

void ScriptMap::sync_text_to_vm(const ScriptWindow& w) {
    using namespace script;
    vm_.w16(w.record + kTextX, u16(w.content.x));
    vm_.w16(w.record + kTextY, u16(w.content.y));
    vm_.w16(w.record + kTextFlags, u16(w.content.flags));
    if (w.record == kTextWindows) vm_.w16(kChoiceCount, u16(static_cast<unsigned>(w.content.choices.size())));
}

bool ScriptMap::framed_window(const ScriptWindow& w) const {
    return !(vm_.r16(w.record + script::kTextState) & 1);
}

void ScriptMap::text_box() {
    ScriptWindow& w = text_.main;
    sync_text_from_vm(w);
    text_window_clear(w.content);
    w.open = true;
    out_.text().place(w.content, placement(w));
    if (framed_window(w)) out_.text().frame(w.content, placement(w));
}

void ScriptMap::open_window() {
    ScriptWindow& w = text_.main;
    // $8CB097: two rows immediately and then one per pass ($8CB165-$8CB1A4). With the display off, open all rows at
    // once ($8CB184).
    sync_text_from_vm(w);
    const bool rolls =
        framed_window(w) && !(vm_.mem[script::kBrightness] & script::kForcedBlank) && w.content.height > 2;
    if (!rolls) return text_box();
    text_window_clear(w.content);
    w.open = true;
    opening_ = 2;
    vm_.suspend();
}

void ScriptMap::open_pass() {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): only called with opening_ set.
    const int rows = (*opening_)++;
    out_.text().roll_down(text_.main.content, placement(text_.main), rows);
    if (rows < text_.main.content.height) return inner_pass();  // A Game Over in the inner pass interrupts the opening
    opening_.reset();
    continue_pass();
}

void ScriptMap::set_font(int index) {
    if (index >= kFontCount) return vm_.fail("SET_FONT behind the table $8CEAE7");
    font_ = read_font(rom_, index);
}

void ScriptMap::show_text(int id) {
    // $8CA198: the writer runs inside the command, with one inner pass per pause, slow glyph or frame spent
    // waiting.
    sync_text_from_vm(text_.main);
    writer_.emplace(text_.main.content, font_, vm_.text(id), script::character_names(vm_.mem), true);
    pause_left_ = 0;
    clear_waits_ = 0;
    button_wait_.reset();
    text_step_ = advance_text();
    if (text_step_ != TextStep::Done) return vm_.suspend();  // after_runner calls the first inner pass
    writer_.reset();
}

void ScriptMap::show_message(std::uint32_t entry) {
    // $8CA198 from $8CC7F9: messages are written in one go, with no pauses or slow glyphs.
    text_box();
    TextWriter writer(text_.main.content, font_, script::message_text(vm_, entry), script::character_names(vm_.mem),
                      true);
    TextStop stop = writer.next();
    while (stop == TextStop::Pause && writer.pause_frames() == 0) stop = writer.next();
    sync_text_to_vm(text_.main);
    if (stop != TextStop::End) vm_.fail("Meldung mit Pause oder Warten, ohne Nachbau");
}

void ScriptMap::clear_window(int width, int height, std::function<void()> then) {
    const int frames = window_clear_frames(width, height);
    if (frames == 0) return then();
    wait_frames(frames, true, then);
}

void ScriptMap::clear_text() {
    // $8CB1AC resets only the window tilemap. The tiles with the last text remain in VRAM (checkpoint 27 dump)
    // until MSGBOX clears them.
    text_.main.open = false;
    out_.text().close(text_.main.content, placement(text_.main));
}

void ScriptMap::close_window(std::function<void()> then) {
    // $8CB27B: only open framed windows slide shut. With the display off, they close without passes ($8CB29A).
    const std::uint16_t state = vm_.r16(text_.main.record + script::kTextState);
    if (!framed_window(text_.main) || !(state & 2) || (vm_.mem[script::kBrightness] & script::kForcedBlank)) {
        clear_text();
        return then();
    }
    closing_ = WindowClosing{text_.main.content.height, std::move(then)};
    vm_.suspend();
}

void ScriptMap::close_pass() {
    // $8CB247-$8CB2B6: while at least three rows remain, remove one per pass. Remove the rest at once, then return
    // from the command.
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): only called with closing_ set.
    WindowClosing& c = *closing_;
    if (c.rows >= 3) {
        out_.text().roll_up(text_.main.content, placement(text_.main), --c.rows);
        return inner_pass();
    }
    const std::function<void()> then = std::move(c.then);
    closing_.reset();
    clear_text();
    then();
    continue_pass();
}

// $8CAB84: draw the pointer ($8CA960), run one inner pass, then read buttons ($0104 & $DF00 with repeat $808838).
// Up and left select the previous answer. Down and right select the next, with wraparound. B confirms and Y cancels
// with $FFFF.
// ponytail: the non-wrapping variant (bit 1 of $0621) is absent since no text uses it so far.
bool ScriptMap::start_choice(int first) {
    if (text_.main.content.choices.empty()) return false;
    choosing_ = ChoiceInput{};
    choosing_->line = first < static_cast<int>(text_.main.content.choices.size()) ? first : 0;
    choice_pointer(true);
    return true;
}

void ScriptMap::choice_pointer(bool shown) {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): only called with choosing_ set.
    const TextChoice& at = text_.main.content.choices[static_cast<std::size_t>(choosing_->line)];
    text_blit(text_.main.content, font_, at.glyph, at.x, at.y);
    if (!shown) text_.main.content.glyphs.back().style |= kTextErase;
}

void ScriptMap::choice_pass() {
    constexpr std::uint16_t kBack = 0x0A00, kOn = 0x0500, kAll = 0xFFF0;
    constexpr std::uint16_t kMoveSound = 0x0003, kPickSound = 0x0012;
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): only called with choosing_ set.
    ChoiceInput& c = *choosing_;
    const std::uint16_t keys = c.repeat.update(peek_u16(vm_.mem, kPadLatchAddress) & 0xDF00);
    const auto lines = static_cast<int>(text_.main.content.choices.size());
    const bool back = (keys & kBack) != 0, on = !back && (keys & kOn) != 0;
    const bool cancel = !back && !on && (keys & static_cast<std::uint16_t>(Pad::Y)) != 0,
               pick = !back && !on && !cancel && (keys & static_cast<std::uint16_t>(Pad::B)) != 0;
    if (back || on) {
        play_sound(kMoveSound);
        choice_pointer(false);
        c.line = (c.line + (back ? lines - 1 : 1)) % lines;
        choice_pointer(true);
    }
    if (!cancel && !pick) return inner_pass();
    if (pick) {
        play_sound(kPickSound);
        choice_pointer(false);
    }
    take_buttons(vm_.mem, kAll);
    vm_.answer(pick ? static_cast<std::uint16_t>(c.line) : std::uint16_t{0xFFFF});
    text_.main.content.choices.clear();
    vm_.w16(kChoiceCount, 0);
    choosing_.reset();
    continue_pass();
}

bool ScriptMap::take_confirm() {
    return take_buttons(vm_.mem, kConfirmButtons) != 0;
}

void ScriptMap::more_mark(bool shown) {
    // Only framed windows show the marker ($8CB925).
    if (framed_window(text_.main)) out_.text().more_mark(text_.main.content, placement(text_.main), shown);
}

ScriptMap::TextStep ScriptMap::wait_for_button() {
    // $8CA60F/$8CA674: show the marker every 32 frames and hide it after 16, running one pass at a time until a
    // button is pressed. A full window ($8CA73D) has no marker.
    if (button_wait_ != TextStop::Full) {
        const unsigned phase = vm_.r16(script::kNmiCount) & 0x1F;
        if (phase == 0) more_mark(true);
        if (phase == 0x10) more_mark(false);
    }
    return TextStep::Pass;
}

ScriptMap::TextStep ScriptMap::advance_text() {
    // Pass calls an inner pass, Wait delays one frame without a pass (clearing), and Done finishes.
    // The order of && operands is significant. The countdown is intentional.
    // NOLINTBEGIN(bugprone-inc-dec-in-conditions)
    if (clear_waits_ > 0 && --clear_waits_ > 0) return TextStep::Wait;
    if (button_wait_) {
        if (!take_confirm()) return wait_for_button();
        const bool clears = *button_wait_ != TextStop::Wait85;  // $8CA6AD, 0x85 continues in the same window
        if (button_wait_ != TextStop::Full) more_mark(false);
        button_wait_.reset();
        if (clears) clear_waits_ = window_clear_frames(text_.main.content.width, text_.main.content.height);
        if (clear_waits_ > 0) return TextStep::Wait;
    }
    // A button also ends a pause ($8CA5EF).
    if (pause_left_ > 0 && take_confirm()) pause_left_ = 0;
    if (pause_left_ > 0 && --pause_left_ > 0) return TextStep::Pass;
    // NOLINTEND(bugprone-inc-dec-in-conditions)
    return run_writer();
}

ScriptMap::TextStep ScriptMap::run_writer() {
    for (;;) {
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access): advance_text only runs with writer_ set.
        const TextStop s = writer_->next();
        sync_text_to_vm(text_.main);
        switch (s) {
            case TextStop::End:
                return TextStep::Done;
            case TextStop::Pause:
                // NOLINTNEXTLINE(bugprone-unchecked-optional-access): advance_text only runs with writer_ set.
                pause_left_ = writer_->pause_frames();
                if (pause_left_ > 0) return TextStep::Pass;
                break;
            case TextStop::Frame:
                return TextStep::Pass;
            case TextStop::Clear87:  // $8CA6B5 clears the window ($8CB2F2)
                clear_waits_ = window_clear_frames(text_.main.content.width, text_.main.content.height);
                if (clear_waits_ > 0) return TextStep::Wait;
                break;
            case TextStop::Full:
                // $8CA735: with the display off, a full window clears immediately.
                if (vm_.mem[script::kBrightness] & script::kForcedBlank) {
                    clear_waits_ = window_clear_frames(text_.main.content.width, text_.main.content.height);
                    if (clear_waits_ > 0) return TextStep::Wait;
                    break;
                }
                [[fallthrough]];
            case TextStop::Wait85:
            case TextStop::Page86:
                take_confirm();  // $8CA60B: ignore buttons already held
                button_wait_ = s;
                return wait_for_button();
        }
    }
}

}  // namespace evermore

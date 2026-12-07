// Textfenster der Skripte auf der Karte (scene/script_map.h): aufbauen, Text setzen mit Pausen und Knopfwarten
// ($8CA198), schließen. Die Fensterstruktur steht im Speicher der VM (script/text_box.h), die Tilemap macht die
// SNES-Ausgabe (scene/text_screen_snes).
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

// Tasten, die Pausen und Wartestellen im Text beenden ($8CA5EF, $8CA608).
constexpr std::uint16_t kConfirmButtons = Pad::B | Pad::Y | Pad::Start | Pad::A | Pad::X;

// $8CB2F2: Breite * Höhe * 16 Byte Kacheln, je voller Block von $800 Byte ein Bild.
int window_clear_frames(int width, int height) {
    return (width * height * 16) >> 11;
}

}  // namespace

void ScriptMap::sync_text_from_vm() {
    using namespace script;
    const auto f = [this](std::uint16_t field) { return static_cast<std::int16_t>(vm_.r16(kTextWindows + field)); };
    text_.window.x = f(kTextX);
    text_.window.y = f(kTextY);
    text_.window.space = f(kTextSpace);
    text_.window.spacing = f(kTextSpacing);
    text_.window.line_gap = f(kTextGap);
    text_.window.margin = f(kTextMargin);
    text_.window.top = f(kTextTop);
    text_.window.flags = vm_.r16(kTextWindows + kTextFlags);
    text_.window.width = f(kTextWidth);
    text_.window.height = f(kTextHeight);
}

void ScriptMap::sync_text_to_vm() {
    using namespace script;
    vm_.w16(kTextWindows + kTextX, u16(text_.window.x));
    vm_.w16(kTextWindows + kTextY, u16(text_.window.y));
    vm_.w16(kTextWindows + kTextFlags, u16(text_.window.flags));
}

bool ScriptMap::framed_window() const {
    return !(vm_.r16(script::kTextWindows + script::kTextState) & 1);
}

void ScriptMap::text_box() {
    sync_text_from_vm();
    text_window_clear(text_.window);
    text_.open = true;
    out_.text().place(text_.window, placement());
    if (framed_window()) out_.text().frame(text_.window, placement());
}

void ScriptMap::open_window() {
    // $8CB097: zwei Zeilen sofort, dann je Durchlauf eine ($8CB165-$8CB1A4), bei abgeschaltetem Bild alle auf einmal
    // ($8CB184).
    sync_text_from_vm();
    const bool rolls =
        framed_window() && !(vm_.mem[script::kBrightness] & script::kForcedBlank) && text_.window.height > 2;
    if (!rolls) return text_box();
    text_window_clear(text_.window);
    text_.open = true;
    opening_ = 2;
    vm_.suspend();
}

void ScriptMap::open_pass() {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): nur mit opening_ gerufen.
    const int rows = (*opening_)++;
    out_.text().roll_down(text_.window, placement(), rows);
    if (rows < text_.window.height) return inner_pass();  // ein Game Over daraus bricht das Auffahren ab
    opening_.reset();
    continue_pass();
}

void ScriptMap::show_text(int id) {
    // $8CA198: der Setzer läuft im Befehl; je Pause, langsamer Glyphe und Bild im Warten ein innerer Durchlauf.
    sync_text_from_vm();
    writer_.emplace(text_.window, font_, text_raw(rom_, id), std::array<std::string, 0x30>{}, true);
    pause_left_ = 0;
    clear_waits_ = 0;
    button_wait_.reset();
    text_step_ = advance_text();
    if (text_step_ != TextStep::Done) return vm_.suspend();  // after_runner ruft den ersten inneren Durchlauf
    writer_.reset();
}

void ScriptMap::show_message(int id) {
    // $8CA198 aus $8CC7F9: der Text steht in einem Zug; Pausen und langsame Glyphen haben Meldungen nicht.
    text_box();
    TextWriter writer(text_.window, font_, text_raw(rom_, id), std::array<std::string, 0x30>{}, true);
    TextStop stop = writer.next();
    while (stop == TextStop::Pause && writer.pause_frames() == 0) stop = writer.next();
    sync_text_to_vm();
    if (stop != TextStop::End) vm_.fail("Meldung mit Pause oder Warten, ohne Nachbau");
}

void ScriptMap::clear_window(int width, int height, std::function<void()> then) {
    const int frames = window_clear_frames(width, height);
    if (frames == 0) return then();
    wait_frames(frames, true, then);
}

void ScriptMap::clear_text() {
    // $8CB1AC setzt nur die Tilemap des Fensters zurück; die Kacheln mit dem letzten Text bleiben im VRAM stehen
    // (Abzug Prüfpunkt 27), bis MSGBOX sie wieder leert.
    text_.open = false;
    out_.text().close(text_.window, placement());
}

void ScriptMap::close_window(std::function<void()> then) {
    // $8CB27B: nur offene gerahmte Fenster fahren zu, bei abgeschaltetem Bild ohne Durchläufe ($8CB29A).
    const std::uint16_t state = vm_.r16(script::kTextWindows + script::kTextState);
    if (!framed_window() || !(state & 2) || (vm_.mem[script::kBrightness] & script::kForcedBlank)) {
        clear_text();
        return then();
    }
    closing_ = Closing{text_.window.height, std::move(then)};
    vm_.suspend();
}

void ScriptMap::close_pass() {
    // $8CB247-$8CB2B6: solange mindestens drei Zeilen stehen, je eine weniger und ein Durchlauf; dann der Rest auf
    // einmal und der Befehl kehrt zurück.
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): nur mit closing_ gerufen.
    Closing& c = *closing_;
    if (c.rows >= 3) {
        out_.text().roll_up(text_.window, placement(), --c.rows);
        return inner_pass();
    }
    const std::function<void()> then = std::move(c.then);
    closing_.reset();
    clear_text();
    then();
    continue_pass();
}

bool ScriptMap::take_confirm() {
    return take_buttons(vm_.mem, kConfirmButtons) != 0;
}

void ScriptMap::more_mark(bool shown) {
    // Nur gerahmte Fenster zeigen sie ($8CB925).
    if (framed_window()) out_.text().more_mark(text_.window, placement(), shown);
}

ScriptMap::TextStep ScriptMap::wait_for_button() {
    // $8CA60F/$8CA674: je 32 Bilder die Marke an und nach 16 aus, ein Durchlauf, bis eine Taste kommt. Bei vollem
    // Fenster ($8CA73D) ohne Marke.
    if (button_wait_ != TextStop::Full) {
        const unsigned phase = vm_.r16(script::kNmiCount) & 0x1F;
        if (phase == 0) more_mark(true);
        if (phase == 0x10) more_mark(false);
    }
    return TextStep::Pass;
}

ScriptMap::TextStep ScriptMap::advance_text() {
    // Pass: der Setzer ruft jetzt einen Durchlauf, Wait: er wartet ein Bild ohne Durchlauf (Leeren), Done: fertig.
    // && legt die Reihenfolge fest, das Herunterzählen ist Absicht.
    // NOLINTBEGIN(bugprone-inc-dec-in-conditions)
    if (clear_waits_ > 0 && --clear_waits_ > 0) return TextStep::Wait;
    if (button_wait_) {
        if (!take_confirm()) return wait_for_button();
        const bool clears = *button_wait_ != TextStop::Wait85;  // $8CA6AD, nach 0x85 geht es im Fenster weiter
        if (button_wait_ != TextStop::Full) more_mark(false);
        button_wait_.reset();
        if (clears) clear_waits_ = window_clear_frames(text_.window.width, text_.window.height);
        if (clear_waits_ > 0) return TextStep::Wait;
    }
    // Eine Taste beendet auch die Pause ($8CA5EF).
    if (pause_left_ > 0 && take_confirm()) pause_left_ = 0;
    if (pause_left_ > 0 && --pause_left_ > 0) return TextStep::Pass;
    // NOLINTEND(bugprone-inc-dec-in-conditions)
    return run_writer();
}

ScriptMap::TextStep ScriptMap::run_writer() {
    for (;;) {
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access): advance_text läuft nur mit gesetztem writer_.
        const TextStop s = writer_->next();
        sync_text_to_vm();
        switch (s) {
            case TextStop::End:
                return TextStep::Done;
            case TextStop::Pause:
                // NOLINTNEXTLINE(bugprone-unchecked-optional-access): advance_text läuft nur mit gesetztem writer_.
                pause_left_ = writer_->pause_frames();
                if (pause_left_ > 0) return TextStep::Pass;
                break;
            case TextStop::Frame:
                return TextStep::Pass;
            case TextStop::Clear87:  // $8CA6B5 leert das Fenster ($8CB2F2)
                clear_waits_ = window_clear_frames(text_.window.width, text_.window.height);
                if (clear_waits_ > 0) return TextStep::Wait;
                break;
            case TextStop::Full:
                // $8CA735: bei abgeschaltetem Bild wartet das volle Fenster nicht, es wird nur geleert.
                if (vm_.mem[script::kBrightness] & script::kForcedBlank) {
                    clear_waits_ = window_clear_frames(text_.window.width, text_.window.height);
                    if (clear_waits_ > 0) return TextStep::Wait;
                    break;
                }
                [[fallthrough]];
            case TextStop::Wait85:
            case TextStop::Page86:
                take_confirm();  // $8CA60B: was schon gedrückt war, zählt nicht
                button_wait_ = s;
                return wait_for_button();
        }
    }
}

}  // namespace evermore

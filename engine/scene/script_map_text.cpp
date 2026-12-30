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
constexpr std::uint16_t kChoiceCount = 0x061F;  // Zahl der Antworten, bis eine gewählt ist

// $8CB2F2: Breite * Höhe * 16 Byte Kacheln, je voller Block von $800 Byte ein Bild.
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
    // $8CB097: zwei Zeilen sofort, dann je Durchlauf eine ($8CB165-$8CB1A4), bei abgeschaltetem Bild alle auf einmal
    // ($8CB184).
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
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): nur mit opening_ gerufen.
    const int rows = (*opening_)++;
    out_.text().roll_down(text_.main.content, placement(text_.main), rows);
    if (rows < text_.main.content.height) return inner_pass();  // ein Game Over daraus bricht das Auffahren ab
    opening_.reset();
    continue_pass();
}

void ScriptMap::set_font(int index) {
    if (index >= kFontCount) return vm_.fail("SET_FONT behind the table $8CEAE7");
    font_ = read_font(rom_, index);
}

void ScriptMap::show_text(int id) {
    // $8CA198: der Setzer läuft im Befehl; je Pause, langsamer Glyphe und Bild im Warten ein innerer Durchlauf.
    sync_text_from_vm(text_.main);
    writer_.emplace(text_.main.content, font_, vm_.text(id), script::character_names(vm_.mem), true);
    pause_left_ = 0;
    clear_waits_ = 0;
    button_wait_.reset();
    text_step_ = advance_text();
    if (text_step_ != TextStep::Done) return vm_.suspend();  // after_runner ruft den ersten inneren Durchlauf
    writer_.reset();
}

void ScriptMap::show_message(std::uint32_t entry) {
    // $8CA198 aus $8CC7F9: der Text steht in einem Zug; Pausen und langsame Glyphen haben Meldungen nicht.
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
    // $8CB1AC setzt nur die Tilemap des Fensters zurück; die Kacheln mit dem letzten Text bleiben im VRAM stehen
    // (Abzug Prüfpunkt 27), bis MSGBOX sie wieder leert.
    text_.main.open = false;
    out_.text().close(text_.main.content, placement(text_.main));
}

void ScriptMap::close_window(std::function<void()> then) {
    // $8CB27B: nur offene gerahmte Fenster fahren zu, bei abgeschaltetem Bild ohne Durchläufe ($8CB29A).
    const std::uint16_t state = vm_.r16(text_.main.record + script::kTextState);
    if (!framed_window(text_.main) || !(state & 2) || (vm_.mem[script::kBrightness] & script::kForcedBlank)) {
        clear_text();
        return then();
    }
    closing_ = WindowClosing{text_.main.content.height, std::move(then)};
    vm_.suspend();
}

void ScriptMap::close_pass() {
    // $8CB247-$8CB2B6: solange mindestens drei Zeilen stehen, je eine weniger und ein Durchlauf; dann der Rest auf
    // einmal und der Befehl kehrt zurück.
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): nur mit closing_ gerufen.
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

// $8CAB84: Zeiger zeichnen ($8CA960), ein innerer Durchlauf, Tasten ($0104 & $DF00 mit Wiederholung $808838). Hoch und
// links eine Antwort zurück, runter und rechts eine vor, mit Umlauf; B wählt, Y bricht mit $FFFF ab.
// ponytail: die Variante ohne Umlauf (Bit 1 von $0621) setzt kein Text bisher und fehlt.
bool ScriptMap::start_choice(int first) {
    if (text_.main.content.choices.empty()) return false;
    choosing_ = ChoiceInput{};
    choosing_->line = first < static_cast<int>(text_.main.content.choices.size()) ? first : 0;
    choice_pointer(true);
    return true;
}

void ScriptMap::choice_pointer(bool shown) {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): nur mit choosing_ gerufen.
    const TextChoice& at = text_.main.content.choices[static_cast<std::size_t>(choosing_->line)];
    text_blit(text_.main.content, font_, at.glyph, at.x, at.y);
    if (!shown) text_.main.content.glyphs.back().style |= kTextErase;
}

void ScriptMap::choice_pass() {
    constexpr std::uint16_t kBack = 0x0A00, kOn = 0x0500, kAll = 0xFFF0;
    constexpr std::uint16_t kMoveSound = 0x0003, kPickSound = 0x0012;
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): nur mit choosing_ gerufen.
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
    // Nur gerahmte Fenster zeigen sie ($8CB925).
    if (framed_window(text_.main)) out_.text().more_mark(text_.main.content, placement(text_.main), shown);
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
        if (clears) clear_waits_ = window_clear_frames(text_.main.content.width, text_.main.content.height);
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
        sync_text_to_vm(text_.main);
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
                clear_waits_ = window_clear_frames(text_.main.content.width, text_.main.content.height);
                if (clear_waits_ > 0) return TextStep::Wait;
                break;
            case TextStop::Full:
                // $8CA735: bei abgeschaltetem Bild wartet das volle Fenster nicht, es wird nur geleert.
                if (vm_.mem[script::kBrightness] & script::kForcedBlank) {
                    clear_waits_ = window_clear_frames(text_.main.content.width, text_.main.content.height);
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

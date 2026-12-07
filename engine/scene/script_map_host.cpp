// Wirt der Skriptbefehle (script::ScriptHost) einer Karte: Ton, Kartenobjekte, Bildwarten, Farbblende, Schirme und
// Textfenster. Kartenwechsel: script_map_load.cpp.
#include <algorithm>
#include <string>
#include <utility>

#include "scene/script_map.h"
#include "script/ops.h"
#include "script/text_box.h"
#include "text/dialogue.h"

namespace evermore {

using script::kApuCounter;
using script::kVolumeStep;
using script::u16;

namespace {

constexpr std::uint32_t kSongTable = 0x8C87E0;  // $8C:87E0: Lied je Skriptwert ($8CDABF), negativ = keins
constexpr std::uint16_t kSoundHandle = 0x243B;  // Parameter des Kommandos $30 vor jedem Klang ($8CDA90)
constexpr std::uint16_t kLastSound = 0x0E51;
constexpr std::uint32_t kSoundTable = 0x8C8700;  // Wort je Klangnummer (Byte-Abstand), negativ = keins

// $8CB2F2: Breite * Höhe * 16 Byte Kacheln, je voller Block von $800 Byte ein Bild.
int window_clear_frames(int width, int height) {
    return (width * height * 16) >> 11;
}

}  // namespace

void ScriptMap::music(std::uint8_t id) {
    // $8CDABF: Kommandos $1A, $2A ($A0), $2C, dann lädt $8C85E7 das Lied (song(): der Ablauf startet es); nach dem
    // Hochladen zählt der Treiber von vorn, mit $02 und $06 steht der Zähler auf 3.
    send_apu(0x1A, 0x0000);
    send_apu(0x2A, 0x00A0);
    send_apu(0x2C, 0x0000);
    const std::uint32_t t = kSongTable + id;
    const int song = vm_.rom16(t);
    if (!(song & 0x8000)) vm_.w16(kSong, u16(song + 1));
    vm_.mem[kApuCounter] = 3;  // ponytail: Lied 0 (ohne $06) kommt im Slice nicht vor
    // Das Hochladen hält im Original die Hauptschleife an (NMI aus, je nach Lied 60-90 Bilder); verlorene Takte baut
    // die Engine nicht nach (docs/plan.md), der Befehl ist sofort fertig.
}

void ScriptMap::send_apu(std::uint8_t cmd, std::uint16_t param) {
    // $8C84F1: der Zähler $9F läuft je Kommando eins weiter und überspringt 0 (Port 2; das Original wartet vorher, bis
    // der Treiber das vorige Kommando bestätigt hat).
    std::uint8_t& counter = vm_.mem[kApuCounter];
    counter = static_cast<std::uint8_t>(counter + 1);
    if (counter == 0) counter = 1;
    apu_.push_back({frame_, cmd, static_cast<std::uint8_t>(param), static_cast<std::uint8_t>(param >> 8)});
}

void ScriptMap::sound(std::uint8_t id) {
    // $8CDA90: erst Kommando $30 mit $243B (danach 0), dann Kommando $04 mit dem Wort ab $8C:8700 + Nummer, wenn es
    // nicht negativ ist ($8C8662, das untere Byte auch nach $0E51).
    send_apu(0x30, vm_.r16(kSoundHandle));
    vm_.w16(kSoundHandle, 0);
    const std::uint32_t t = kSoundTable + id;
    const std::uint16_t v = vm_.rom16(t);
    if (v & 0x8000) return;
    play_sound(v);
}

void ScriptMap::play_sound(std::uint16_t command) {
    vm_.mem[kLastSound] = static_cast<std::uint8_t>(command);  // $8C8662
    send_apu(0x04, command);
}

void ScriptMap::volume_fade(bool in) {
    // $8CE088 / $8CE075: Schritt $9B = +16 oder -16, dann gleich ein Schritt ($8C89B7, sonst einmal je Durchlauf).
    vm_.mem[kVolumeStep] = in ? 0x10 : 0xF0;
    volume_step();
}

void ScriptMap::volume_step() {
    // $8C89B7: Musiklautstärke $9A um $9B weiter, als Kommando $28. Am oberen Ende $FF und Schluss; am unteren Ende
    // Kommandos $1A und $1C, dann landet der Zähler aus $8C84F1 in $9A und geht mit $1C im oberen Byte hinaus.
    std::uint8_t& step = vm_.mem[kVolumeStep];
    std::uint8_t& volume = vm_.mem[script::kMusicVolume];
    if (step == 0) return;
    const int sum = volume + step;
    if (!(step & 0x80)) {
        volume = static_cast<std::uint8_t>(sum > 0xFF ? 0xFF : sum);
        if (sum > 0xFF) step = 0;
        return send_apu(0x28, volume);
    }
    if (sum > 0xFF) {
        volume = static_cast<std::uint8_t>(sum);
        return send_apu(0x28, volume);
    }
    step = 0;
    send_apu(0x1A, 0x0000);
    send_apu(0x1C, 0x8000);
    volume = vm_.mem[kApuCounter];
    send_apu(0x28, u16(0x1C00 | volume));
}

// field_ ab load_map gesetzt, change_map prüft vorher.
// NOLINTBEGIN(bugprone-unchecked-optional-access)
void ScriptMap::set_object(int index, std::uint16_t target, bool immediate) {
    field_->set_object(index, target, immediate);
}

int ScriptMap::object_count() const {
    return static_cast<int>(field_->objects.size());
}

bool ScriptMap::object_at_target(int index) const {
    const auto& o = field_->objects[static_cast<std::size_t>(index)];
    return o.state == o.target;
}
// NOLINTEND(bugprone-unchecked-optional-access)

void ScriptMap::screen_off(std::function<void()> then) {
    // $8085D8: Bild warten, $0106 = $8F, Bild warten, $72 = 0.
    waits_.push_back({true, [this] { vm_.mem[script::kBrightness] = 0x8F; }});
    waits_.push_back({true, [then] { then(); }});
    vm_.suspend();
}

void ScriptMap::camera_placed() {
    // $9094B0 mit $90937E/$9093AF: Tilemaps ganz neu nach der Lage der Ebenen.
    sync_field_camera();
    out_.map().set_window_mirror(out_.text().mirror_rows());
    out_.map().fill(*field_);
}

void ScriptMap::wait_frame(std::function<void()> then) {
    wait_frames(1, true, then);
}

void ScriptMap::color_fade(const ColorFade& f) {
    // Quelle ist der Palettenpuffer (Field::palette, $7E6187), Ziel die sichtbaren Farben; die Farbzyklen schreiben
    // danach nur ihre eigenen Plätze neu.
    for (int i = 0; i < f.count; ++i) {
        const auto n = static_cast<std::size_t>((f.first + i) & 0xFF);
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access): field_ ab load_map gesetzt, change_map prüft vorher.
        field_->colors[n] = script::fade_color(field_->palette[n], f);
    }
    // Die OBJ-Farben rechnet die Figuren-Engine aus ihrem Teil des Palettenpuffers.
    if (f.first + f.count > ObjPaletteSnes::kFirstColor) {
        ColorFade obj = f;
        obj.first = std::max(f.first, ObjPaletteSnes::kFirstColor);
        obj.count = f.first + f.count - obj.first;
        actors_.color_fade(vm_, obj);
    }
}

void ScriptMap::set_layers(std::array<std::uint8_t, 4> v) {
    out_.layers = v;
}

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

void ScriptMap::text_box() {
    sync_text_from_vm();
    text_window_clear(text_.window);
    text_.open = true;
    out_.text().place(text_.window, placement());
}

void ScriptMap::show_text(int id) {
    // $8CA198: der Setzer läuft im Befehl; je Pause und langsamer Glyphe ein innerer Durchlauf.
    sync_text_from_vm();
    writer_.emplace(text_.window, font_, text_raw(rom_, id), std::array<std::string, 0x30>{}, true);
    pause_left_ = 0;
    clear_waits_ = 0;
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

ScriptMap::TextStep ScriptMap::advance_text() {
    // Pass: der Setzer ruft jetzt einen Durchlauf, Wait: er wartet ein Bild ohne Durchlauf (Leeren), Done: fertig.
    // && legt die Reihenfolge fest, das Herunterzählen ist Absicht.
    // NOLINTBEGIN(bugprone-inc-dec-in-conditions)
    if (clear_waits_ > 0 && --clear_waits_ > 0) return TextStep::Wait;
    if (pause_left_ > 0 && --pause_left_ > 0) return TextStep::Pass;
    // NOLINTEND(bugprone-inc-dec-in-conditions)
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
            case TextStop::Wait85:
            case TextStop::Page86:
            case TextStop::Full:  // Warten auf einen Knopf: kommt im Slice bisher nicht vor, der Nachbau endet hier
                vm_.fail("Text wartet auf einen Knopf, ohne Nachbau");
                return TextStep::Done;
        }
    }
}

}  // namespace evermore

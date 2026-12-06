#include "scene/intro.h"

#include <algorithm>

#include "script/main_loop.h"
#include "script/ops.h"
#include "script/text_box.h"
#include "text/dialogue.h"

namespace evermore {

using script::Vm;
using script::u16;

namespace {

constexpr std::uint32_t kStartScriptPacked = 0x0061D4;  // $93:E1D4: Skript des neuen Spiels in Slot $28FC
constexpr std::uint32_t kSongTable = 0x8C87E0;    // $8C:87E0: Lied je Skriptwert ($8CDABF), negativ = keins
constexpr std::uint16_t kRunnerGuard = 0x1438;
constexpr std::uint16_t kMapLayers = 0x0F82;

// Bilder vom MUSIC-Befehl bis zum nächsten Befehl (Lied hochladen mit abgeschaltetem NMI, $8CDABF), gemessen je
// Befehl im Mitschnitt intro_trace.lua. Die Dauer hängt an der CPU-Zeit des Hochladens und der Lage im Bild.
struct Measured {
    std::uint32_t at;  // Adresse des Befehls bzw. Karte
    int frames;
};
constexpr std::array<Measured, 7> kMusicFrames = {{{0x93E8B8, 85},
                                                   {0x93E9D9, 63},
                                                   {0x93EBE4, 84},
                                                   {0x9CE145, 76},
                                                   {0x9CC56D, 63},
                                                   {0x9CC5C2, 84},
                                                   {0x9CC8F8, 75}}};
// Bilder des Kartenladers $908E95 nach screen_off bis zum ersten Befehl des Kartenskripts, gemessen je Zielkarte.
constexpr std::array<Measured, 4> kLoadFrames = {{{2, 21}, {50, 20}, {3, 25}, {70, 29}}};

int measured(std::span<const Measured> table, std::uint32_t at) {
    for (const auto& m : table)
        if (m.at == at) return m.frames;
    return -1;
}

}  // namespace

IntroScene::IntroScene(Bytes rom, std::span<const std::uint8_t> memory)
    : rom_(rom), vm_(rom), font_(read_font(rom, 0)) {
    std::copy_n(memory.begin(), std::min(memory.size(), vm_.mem.size()), vm_.mem.begin());
    script::install_common_ops(vm_, *this);
    script::install_figure_ops(vm_, figures_);
    load_map(kFirstMap);
    // Wie beim Titel: das Skript des neuen Spiels liegt in Slot $28FC, das Kartenskript kommt dahinter.
    for (std::uint16_t x = script::kSlotBase; x < script::kList; x = u16(x + script::kSlotSize))
        vm_.w16(x + script::kSlotState, 0);
    vm_.w16(script::kList, 0);
    vm_.spawn(kStartScriptPacked);
    vm_.start_map(kFirstMap);
}

void IntroScene::load_map(int map) {
    // Ergebnis des Laders $908E95, soweit Skripte und Kamera es lesen.
    FieldCarry carry;
    if (snes_) carry = snes_->carry();
    snes_.reset();
    field_.reset();
    room_ = std::make_unique<Room>(read_room(rom_, map));
    field_.emplace(*room_);
    snes_.emplace(*field_, std::move(carry));
    vm_.w16(script::kMap, static_cast<std::uint16_t>(map));
    script::set_map_bounds(vm_, {0, 0, static_cast<std::uint16_t>(room_->width * 16),
                                 static_cast<std::uint16_t>(room_->height * 16)});
    for (unsigned i = 0; i < 4; ++i) vm_.mem[kMapLayers + i] = room_->header[4 + i];
    vm_.w16(script::kCamTargetX, 0xFFFF);
    vm_.w16(script::kCamTargetY, 0xFFFF);
    vm_.w16(script::kCamSpeed, 0x0080);
    figures_.reset(vm_);
}

bool IntroScene::done() const {
    return map() == 70 && vm_.r16(script::kList) == 0 && !vm_.suspended();
}

// ---------------------------------------------------------------------------------------------------------------
// Takt
// ---------------------------------------------------------------------------------------------------------------
void IntroScene::step() {
    ++frame_;
    if (nmi_) vm_.mem[script::kNmiSeen] = 1;  // NMI am Bildanfang
    if (!waits_.empty()) {
        const Wait w = std::move(waits_.front());
        waits_.erase(waits_.begin());
        nmi_ = waits_.empty() || waits_.front().nmi;
        if (w.after) w.after();
        if (!waits_.empty()) return;
        continue_pass();
        return;
    }
    if (writer_) {
        if (advance_text()) return inner_pass();
        writer_.reset();
        continue_pass();
        return;
    }
    begin_pass();
    vm_.run_slots();
    after_runner();
}

void IntroScene::begin_pass() {
    vm_.count_tick();
    if (on_pass) on_pass(*this);
}

void IntroScene::after_runner() {
    // Unterbrochen: bei einem Text ruft der Setzer gleich den ersten inneren Durchlauf, bei einer Wartestelle endet
    // das Bild hier. Sonst der Rest des Durchlaufs.
    if (vm_.suspended()) {
        if (writer_ && waits_.empty()) inner_pass();
        return;
    }
    end_pass();
}

void IntroScene::continue_pass() {
    // Nach einer Wartestelle oder einem fertigen Text kehrt der unterbrochene Befehl zurück, der Läufer macht weiter.
    vm_.resume();
    after_runner();
}

void IntroScene::inner_pass() {
    // $8EE3EF aus dem Setzer: alles außer dem Läufer ($1438 gesetzt).
    vm_.w16(kRunnerGuard, 1);
    begin_pass();
    end_pass();
    vm_.w16(kRunnerGuard, 0);
}

void IntroScene::end_pass() {
    // Rest eines Durchlaufs nach dem Läufer: Figuren (fehlen noch), Blende $8EE5AE, Karte $90983E mit Kamera.
    script::step_fade(vm_);
    field_->tick_objects();
    script::move_camera(vm_);
    field_->set_camera(vm_.r16(script::kScrollX), vm_.r16(script::kScrollY));
    field_->tick_animation();
    snes_->stream(*field_);
    snes_->stamp(*field_);
    snes_->sync(*field_);
    snes_->nmi();
}

void IntroScene::wait_frames(int n, bool nmi, std::function<void()> then) {
    for (int i = 0; i < n; ++i) waits_.push_back({nmi, i + 1 == n ? then : std::function<void()>{}});
    nmi_ = waits_.front().nmi;
    vm_.suspend();
}

std::uint32_t IntroScene::op_address() const {
    // Befehlsbyte des laufenden Befehls mit einem Byte Operand (pc steht dahinter)
    return (vm_.pc() & 0xFF0000) | u16((vm_.pc() & 0xFFFF) - 2);
}

// ---------------------------------------------------------------------------------------------------------------
// ScriptHost
// ---------------------------------------------------------------------------------------------------------------
void IntroScene::music(std::uint8_t id) {
    sounds_.push_back({IntroSound::Kind::Music, frame_, id});
    const std::uint32_t t = kSongTable + id;
    const int song = vm_.rom8(t) | vm_.rom8(t + 1) << 8;
    if (!(song & 0x8000)) vm_.w16(kSong, u16(song + 1));
    const int frames = measured(kMusicFrames, op_address());
    if (frames < 0) return vm_.fail("MUSIC ohne gemessene Ladezeit");
    wait_frames(frames, false, {});
}

void IntroScene::sound(std::uint8_t id) {
    sounds_.push_back({IntroSound::Kind::Sound, frame_, id});
}

void IntroScene::volume_fade(bool in) {
    sounds_.push_back({in ? IntroSound::Kind::VolumeIn : IntroSound::Kind::VolumeOut, frame_, 0});
}

void IntroScene::set_object(int index, std::uint16_t target, bool immediate) {
    field_->set_object(index, target, immediate);
}

int IntroScene::object_count() const {
    return static_cast<int>(field_->objects.size());
}

bool IntroScene::object_at_target(int index) const {
    const auto& o = field_->objects[static_cast<std::size_t>(index)];
    return o.state == o.target;
}

void IntroScene::screen_off(std::function<void()> then) {
    // $8085D8: Bild warten, $0106 = $8F, Bild warten, $72 = 0.
    waits_.push_back({true, [this] { vm_.mem[script::kBrightness] = 0x8F; }});
    waits_.push_back({true, [this, then] {
                          vm_.mem[script::kNmiSeen] = 0;
                          then();
                      }});
    vm_.suspend();
}

void IntroScene::wait_frame(std::function<void()> then) {
    wait_frames(1, true, std::move(then));
}

void IntroScene::set_layers(std::array<std::uint8_t, 4> v) {
    layers_ = v;
}

void IntroScene::change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()> then) {
    const int frames = measured(kLoadFrames, static_cast<std::uint32_t>(map));
    if (frames < 0) return vm_.fail("Kartenwechsel ohne gemessene Ladezeit");
    load_map(map);
    for (const std::uint16_t p : {script::kBoy, script::kDog})
        if (const std::uint16_t f = vm_.r16(p)) script::Figures::place(vm_, f, x, y);
    wait_frames(frames, true, std::move(then));
}

// ---------------------------------------------------------------------------------------------------------------
// Textfenster
// ---------------------------------------------------------------------------------------------------------------
void IntroScene::sync_text_from_vm() {
    using namespace script;
    const auto f = [this](std::uint16_t field) { return static_cast<std::int16_t>(vm_.r16(kTextWindows + field)); };
    text_.x = f(kTextX);
    text_.y = f(kTextY);
    text_.space = f(kTextSpace);
    text_.spacing = f(kTextSpacing);
    text_.line_gap = f(kTextGap);
    text_.margin = f(kTextMargin);
    text_.top = f(kTextTop);
    text_.flags = vm_.r16(kTextWindows + kTextFlags);
    text_.width = f(kTextWidth);
    text_.height = f(kTextHeight);
}

void IntroScene::sync_text_to_vm() {
    using namespace script;
    vm_.w16(kTextWindows + kTextX, u16(text_.x));
    vm_.w16(kTextWindows + kTextY, u16(text_.y));
    vm_.w16(kTextWindows + kTextFlags, u16(text_.flags));
}

void IntroScene::text_box() {
    sync_text_from_vm();
    text_window_clear(text_);
    text_open_ = true;
}

void IntroScene::show_text(int id) {
    // $8CA198: der Setzer läuft im Befehl; je Pause und langsamer Glyphe ein innerer Durchlauf.
    sync_text_from_vm();
    writer_.emplace(text_, font_, text_raw(rom_, id), std::array<std::string, 0x30>{}, true);
    pause_left_ = 0;
    if (advance_text())
        vm_.suspend();  // after_runner ruft den ersten inneren Durchlauf
    else
        writer_.reset();
}

void IntroScene::clear_text() {
    text_window_clear(text_);
    text_open_ = false;
}

bool IntroScene::advance_text() {
    // true: der Setzer ruft jetzt einen Durchlauf (das Bild endet), false: Text fertig.
    if (pause_left_ > 0 && --pause_left_ > 0) return true;
    for (;;) {
        const TextStop s = writer_->next();
        sync_text_to_vm();
        switch (s) {
            case TextStop::End:
                return false;
            case TextStop::Pause:
                pause_left_ = writer_->pause_frames();
                if (pause_left_ > 0) return true;
                break;
            case TextStop::Frame:
                return true;
            case TextStop::Clear87:
                break;
            default:  // Knopf: im Vorspann kommt keiner, der Setzer wartet je Bild einen Durchlauf
                pause_left_ = 1 << 30;
                return true;
        }
    }
}

}  // namespace evermore

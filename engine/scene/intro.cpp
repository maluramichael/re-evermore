#include "scene/intro.h"

#include <algorithm>
#include <utility>

#include "script/main_loop.h"
#include "script/motion.h"
#include "script/ops.h"
#include "script/text_box.h"
#include "text/dialogue.h"

namespace evermore {

using script::u16;
using script::Vm;

namespace {

constexpr std::uint32_t kStartScriptPacked = 0x0061D4;  // $93:E1D4: Skript des neuen Spiels in Slot $28FC
constexpr std::uint32_t kSongTable = 0x8C87E0;          // $8C:87E0: Lied je Skriptwert ($8CDABF), negativ = keins
constexpr std::uint16_t kRunnerGuard = 0x1438;
constexpr std::uint16_t kPaletteHold = 0x22EB;
constexpr std::uint16_t kApuCounter = 0x009F;                    // Zähler der Kommandos an den Soundtreiber ($8C84F1)
constexpr std::uint16_t kVolume = 0x009A, kVolumeStep = 0x009B;  // Musiklautstärke und Schritt je Durchlauf
constexpr std::uint16_t kSoundHandle = 0x243B;  // Parameter des Kommandos $30 vor jedem Klang ($8CDA90)
constexpr std::uint16_t kLastSound = 0x0E51;
constexpr std::uint32_t kSoundTable = 0x8C8700;   // Wort je Klangnummer (Byte-Abstand), negativ = keins
constexpr std::uint16_t kPaletteBuffer = 0x6187;  // $7E:6187: Palettenpuffer, Quelle der Farbblende (Field::palette)
constexpr std::uint16_t kParallaxX = 0x22FA, kParallaxY = 0x22FB, kParallaxSubX = 0x2417, kParallaxAddX = 0x241B;
constexpr std::size_t kTextColors = 0x0424E4;  // $C4:24E4: CGRAM 0-3 der Textfenster (docs/text.md)

// Bilder vom MUSIC-Befehl bis zum nächsten Befehl (Lied hochladen mit abgeschaltetem NMI, $8CDABF), gemessen je
// Befehl im Mitschnitt intro_trace.lua. Die Dauer hängt an der CPU-Zeit des Hochladens (Liedgröße) und der Lage im
// Bild. Das Hochladen endet mitten im Bild; der Rest des Durchlaufs reicht dann bei allen Messpunkten über den
// nächsten NMI, der nächste Durchlauf kommt ein Bild später (resume_lag_).
struct Measured {
    std::uint32_t at;  // Adresse des Befehls bzw. Karte
    int frames;
};
constexpr std::array<Measured, 7> kMusicFrames = {
    {{0x93E8B8, 85}, {0x93E9D9, 63}, {0x93EBE4, 84}, {0x9CE145, 76}, {0x9CC56D, 63}, {0x9CC5C2, 84}, {0x9CC8F8, 75}}};
// Bilder des Kartenladers $908E95 nach screen_off bis zum ersten Befehl des Kartenskripts, gemessen je Zielkarte. Wie
// beim Lied endet der Lader mitten im Bild und der Durchlauf danach reicht über den nächsten NMI (resume_lag_).
constexpr std::array<Measured, 4> kMapLoadFrames = {{{2, 21}, {50, 20}, {3, 25}, {70, 29}}};

// Bilder, die das Original beim Setzen eines Texts ohne Wartestelle verliert (CPU-Zeit des Setzers, keine
// Wartestelle im Code; Mitschnitt intro_wait_watch.lua: zwischen SHOW_TEXT und dem nächsten Befehl kein $80858C),
// je Befehl gemessen. Die Engine wartet dort ebenso lange, damit die Bildnummern gleich bleiben.
constexpr std::array<Measured, 2> kTextLagFrames = {{{0x93E96F, 2}, {0x93EA16, 1}}};

// Farbblende $97: gemessen mit intro_cost_watch.lua (Bildzeile je Befehl) kostet eine gemischte Farbe etwa 2,4
// Bildzeilen, eine kopierte (Anteil 0 oder ab 256) etwa eine. Ob der Durchlauf damit ins nächste Bild läuft, hängt
// auch an der übrigen Arbeit des Durchlaufs (Figuren, noch nicht nachgebaut): beim Blitz der Explosion reicht schon
// das Kopieren von 143 Farben (Takt $1800), beim Zurückblenden nicht (Takt $1896). Deshalb je Stelle gemessen
// (Adresse der letzten Blende im Durchlauf): Bilder ohne Durchlauf danach, mit und ohne Mischen.
struct FadeLag {
    std::uint32_t at;
    int mixed, copied;
};
constexpr std::array<FadeLag, 2> kFadeLag = {{{0x93DB90, 1, 1}, {0x93DBCB, 1, 0}}};

// $8CB2F2: Breite * Höhe * 16 Byte Kacheln, je voller Block von $800 Byte ein Bild.
int window_clear_frames(int width, int height) {
    return (width * height * 16) >> 11;
}

int measured(std::span<const Measured> table, std::uint32_t at) {
    for (const auto& m : table)
        if (m.at == at) return m.frames;
    return -1;
}

}  // namespace

std::vector<std::uint8_t> IntroScene::start_memory(bool save_present) {
    std::vector<std::uint8_t> mem(0x20000, 0);
    constexpr std::uint16_t kTitleCameraX = 0x200, kTitleCameraSpeed = 0x10;
    const auto put = [&mem](std::uint16_t a, std::uint16_t v) {
        mem[a] = static_cast<std::uint8_t>(v);
        mem[a + 1u] = static_cast<std::uint8_t>(v >> 8);
    };
    if (!save_present) mem[script::kVarsA + (0x492 >> 3)] |= 1u << (0x492 & 7);
    for (const std::uint16_t a : {script::kCamX, script::kScrollX, script::kCamTargetX}) put(a, kTitleCameraX);
    put(script::kCamSpeed, kTitleCameraSpeed);
    return mem;
}

IntroScene::IntroScene(Bytes rom, RoomLookup rooms, std::span<const std::uint8_t> memory, const PpuState& before,
                       int load_frame)
    : rom_(rom),
      vm_(rom),
      font_(read_font(rom, 0)),
      pattern_(window_pattern(rom)),
      rooms_(std::move(rooms)),
      frame_(load_frame - 1),
      first_pass_frame_(load_frame + kLoadFrames) {
    for (std::size_t i = 0; i < text_colors_.size(); ++i) text_colors_[i] = read_u16(rom, kTextColors + 2 * i);
    hud_ = read_hud_assets(rom);
    std::copy_n(memory.begin(), std::min(memory.size(), vm_.mem.size()), vm_.mem.begin());
    script::install_common_ops(vm_, *this);
    script::install_figure_ops(vm_, figures_);
    script::install_motion_ops(vm_);
    script::new_game(vm_);
    // Bank $7F und Streaming-Puffer aus dem Speicher (Reste des Titels), VRAM wie die Namenseingabe es hinterlässt.
    init_bg3(before);
    load_map(kFirstMap, carry_from_wram(vm_.mem), before.vram);
    // Das neue Spiel stellt Junge und Hund beim Laden an (0, 0) ($8FC279, Mitschnitt Bild 2619).
    for (const std::uint16_t f : {script::kBoyEntity, script::kDogEntity}) script::Figures::place(vm_, f, 0, 0);
    // Das Skript des neuen Spiels kommt in den ersten freien Slot ($28FC), das Kartenskript dahinter. Der Slot des
    // Titelskripts ($294B, schlafend bei $93:E753) bleibt belegt, steht aber nicht mehr in der Liste (Abzug von
    // Prüfpunkt 20 und erster Durchlauf im Mitschnitt).
    vm_.spawn(kStartScriptPacked);
    vm_.start_map(kFirstMap);
    compose(shown_);
}

void IntroScene::load_map(int map, FieldCarry carry, std::span<const std::uint8_t> vram_before) {
    // Ergebnis des Laders $908E95, soweit Skripte und Kamera es lesen.
    room_ = rooms_(map);
    if (!room_) return vm_.fail("Karte " + std::to_string(map) + " nicht geladen");
    field_.emplace(*room_);
    // Der Lader füllt im Palettenpuffer nur die Zeilen der Palettenfamilien der Karte; die übrigen behalten, was
    // vorher dort stand (Abzug Prüfpunkt 32: Zeile 7 noch vom Titel), die Farben im CGRAM nicht.
    for (std::size_t i = 16 * (1 + std::min<std::size_t>(room_->families.size(), 7)); i < 128; ++i)
        field_->palette[i] = vm_.r16(kPaletteBuffer + 2 * static_cast<std::uint32_t>(i));
    snes_.emplace(*field_, std::move(carry), vram_before);
    vm_.w16(script::kMap, static_cast<std::uint16_t>(map));
    // Zellraster und Stempel in $7F:0000 (Figuren lesen dort Kollisionswörter, $90981A), Größe in $08EE/$08F0.
    vm_.w16(script::kMapCells, static_cast<std::uint16_t>(room_->width));
    vm_.w16(script::kMapCells + 2u, static_cast<std::uint16_t>(room_->height));
    for (std::size_t k = 0; k < room_->stamps.size(); ++k) {
        const std::uint32_t a =
            script::kMapGrid + 2u * static_cast<std::uint32_t>(room_->grid.size()) + 8u * static_cast<std::uint32_t>(k);
        if (a + 8 > vm_.mem.size()) break;
        vm_.w16(a, room_->stamps[k].bg1);
        vm_.w16(a + 2, room_->stamps[k].bg2);
        vm_.w16(a + 4, room_->stamps[k].collision);
        vm_.w16(a + 6, 0);
    }
    sync_map_grid();
    script::set_map_bounds(
        vm_, {0, 0, static_cast<std::uint16_t>(room_->width * 16), static_cast<std::uint16_t>(room_->height * 16)});
    for (unsigned i = 0; i < 4; ++i) {
        vm_.mem[script::kMapLayers + i] = room_->header[4 + i];
        layers_[i] = room_->header[4 + i];  // der Lader schreibt sie auch in die Register ($90901E)
    }
    for (const std::uint16_t a : {kParallaxSubX, u16(kParallaxSubX + 2), kParallaxAddX, u16(kParallaxAddX + 2)})
        vm_.w16(a, 0);  // $908FFB
    vm_.w16(script::kCamTargetX, 0xFFFF);
    vm_.w16(script::kCamTargetY, 0xFFFF);
    vm_.w16(script::kCamSpeed, 0x0080);
    vm_.mem[script::kBrightness] = script::kForcedBlank | script::kFullBrightness;  // Lader in der Zwangsaustastung
    // Parallaxe ($22FA/$22FB, Field::Parallax): der Lader setzt 0, dann die Anfangsroutine der Scrollart (Kopfbyte 8,
    // Tabelle $908E77: $909A86, $909AAF, $909B40, $909B5D) vor dem ersten Durchlauf. Skripte ändern sie danach.
    constexpr std::array<std::uint8_t, 4> kParallaxStart = {0x10, 0x10, 0x14, 0x0C};
    const int mode = room_->header[8];
    if (mode >= static_cast<int>(kParallaxStart.size())) return vm_.fail("Scrollart ohne Nachbau");
    vm_.mem[kParallaxX] = kParallaxStart[static_cast<std::size_t>(mode)];
    vm_.mem[kParallaxY] = kParallaxStart[static_cast<std::size_t>(mode)];
    vm_.w16(script::kCamFraction, 0);  // $0F3A: im Mitschnitt nach jedem Laden 0
    script::clear_map_variables(vm_);
    script::reset_text_windows(vm_);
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
    // NMI am Bildanfang: was das vorige Bild in die Warteschlangen gestellt hat, geht ins VRAM, die Schatten in
    // die Register; das ist das Bild F. Beim Lied laden ist der NMI aus, die PPU behält das alte Bild.
    if (nmi_) {
        snes_->nmi();
        compose(shown_);
    }
    if (frame_ < first_pass_frame_) return;  // Lader von Karte 49, Bild abgeschaltet
    if (lag_frames_ > 0) {                   // der vorige Durchlauf rechnet noch (Farbblende)
        --lag_frames_;
        return;
    }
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
        text_step_ = advance_text();
        if (text_step_ == TextStep::Pass) return inner_pass();
        if (text_step_ == TextStep::Wait) return;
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
        if (writer_ && waits_.empty() && text_step_ == TextStep::Pass) inner_pass();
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
    // Nach dem Hochladen eines Lieds oder dem Kartenlader läuft dieser Teil schon im nächsten Bild (Port-Protokoll:
    // das Kommando $28 aus $8C89B7 kommt ein Bild nach dem des Befehls).
    tail_frame_ = resume_lag_ ? 1 : 0;
    volume_step();
    tail_frame_ = 0;
    field_->tick_objects();
    sync_map_grid();
    script::move_camera(vm_);
    sync_field_camera();
    field_->tick_animation();
    // Farbzyklen $90D582, ausgesetzt, solange Bit 0 von $22EB steht ($90D58C).
    if (!(vm_.mem[kPaletteHold] & 1)) field_->tick_palettes();
    snes_->stream(*field_);
    snes_->stamp(*field_);
    snes_->sync(*field_);
    if (fade_at_) {
        const auto it =
            std::find_if(kFadeLag.begin(), kFadeLag.end(), [this](const FadeLag& l) { return l.at == fade_at_; });
        if (it == kFadeLag.end())
            vm_.fail("Farbblende ohne gemessene Rechenzeit");
        else
            lag_frames_ = fade_mixed_ ? it->mixed : it->copied;
    }
    fade_at_ = 0;
    fade_mixed_ = false;
    if (resume_lag_) lag_frames_ = std::max(lag_frames_, 1);
    resume_lag_ = false;
}

void IntroScene::sync_map_grid() {
    // Kartenobjekte ändern Zellen; das Original schreibt sie ins Raster $7F:0000.
    for (std::size_t i = 0; i < field_->cells.size(); ++i)
        vm_.w16(script::kMapGrid + 2u * static_cast<std::uint32_t>(i), field_->cells[i]);
}

void IntroScene::sync_field_camera() {
    // Parallaxe aus den Variablen, die Skripte und Lader setzen ($22FA/$22FB, $2417/$2419 = $2258 + $1BF/$1C1,
    // Grundwert $0F3A, Zuschlag $241B/$241D), dann die Lage der Ebenen zum Ausschnitt $59/$5B.
    field_->parallax = {vm_.mem[kParallaxX],         vm_.mem[kParallaxY],           vm_.r16(kParallaxSubX),
                        vm_.r16(kParallaxSubX + 2u), vm_.r16(script::kCamFraction), vm_.r16(kParallaxAddX),
                        vm_.r16(kParallaxAddX + 2u)};
    field_->set_camera(vm_.r16(script::kScrollX), vm_.r16(script::kScrollY));
}

void IntroScene::wait_frames(int n, bool nmi, std::function<void()> then) {
    if (n <= 0) {
        if (then) then();
        return;
    }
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
    // $8CDABF: Kommandos $1A, $2A ($A0), $2C, dann lädt $8C85E7 das Lied (song(): der Ablauf startet es); nach dem
    // Hochladen zählt der Treiber von vorn, mit $02 und $06 steht der Zähler auf 3.
    send_apu(0x1A, 0x0000);
    send_apu(0x2A, 0x00A0);
    send_apu(0x2C, 0x0000);
    const std::uint32_t t = kSongTable + id;
    const int song = vm_.rom8(t) | vm_.rom8(t + 1) << 8;
    if (!(song & 0x8000)) vm_.w16(kSong, u16(song + 1));
    vm_.mem[kApuCounter] = 3;  // ponytail: Lied 0 (ohne $06) kommt im Vorspann nicht vor
    const int frames = measured(kMusicFrames, op_address());
    if (frames < 0) return vm_.fail("MUSIC ohne gemessene Ladezeit");
    wait_frames(frames, false, [this] { resume_lag_ = true; });
}

void IntroScene::send_apu(std::uint8_t cmd, std::uint16_t param) {
    // $8C84F1: der Zähler $9F läuft je Kommando eins weiter und überspringt 0 (Port 2; das Original wartet vorher, bis
    // der Treiber das vorige Kommando bestätigt hat).
    std::uint8_t& counter = vm_.mem[kApuCounter];
    counter = static_cast<std::uint8_t>(counter + 1);
    if (counter == 0) counter = 1;
    apu_.push_back(
        {frame_ + tail_frame_, cmd, static_cast<std::uint8_t>(param), static_cast<std::uint8_t>(param >> 8)});
}

void IntroScene::sound(std::uint8_t id) {
    // $8CDA90: erst Kommando $30 mit $243B (danach 0), dann Kommando $04 mit dem Wort ab $8C:8700 + Nummer, wenn es
    // nicht negativ ist ($8C8662, das untere Byte auch nach $0E51).
    send_apu(0x30, vm_.r16(kSoundHandle));
    vm_.w16(kSoundHandle, 0);
    const std::uint32_t t = kSoundTable + id;
    const std::uint16_t v = u16(vm_.rom8(t) | vm_.rom8(t + 1) << 8);
    if (v & 0x8000) return;
    vm_.mem[kLastSound] = static_cast<std::uint8_t>(v);
    send_apu(0x04, v);
}

void IntroScene::volume_fade(bool in) {
    // $8CE088 / $8CE075: Schritt $9B = +16 oder -16, dann gleich ein Schritt ($8C89B7, sonst einmal je Durchlauf).
    vm_.mem[kVolumeStep] = in ? 0x10 : 0xF0;
    volume_step();
}

void IntroScene::volume_step() {
    // $8C89B7: Musiklautstärke $9A um $9B weiter, als Kommando $28. Am oberen Ende $FF und Schluss; am unteren Ende
    // Kommandos $1A und $1C, dann landet der Zähler aus $8C84F1 in $9A und geht mit $1C im oberen Byte hinaus.
    std::uint8_t& step = vm_.mem[kVolumeStep];
    std::uint8_t& volume = vm_.mem[kVolume];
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

void IntroScene::set_object(int index, std::uint16_t target, bool immediate) {
    field_->set_object(index, target, immediate);
    if (immediate) sync_map_grid();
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
    waits_.push_back({true, [this, then] { then(); }});
    vm_.suspend();
}

void IntroScene::camera_placed() {
    // $9094B0 mit $90937E/$9093AF: Tilemaps ganz neu nach der Lage der Ebenen.
    sync_field_camera();
    snes_->fill(*field_);
}

void IntroScene::wait_frame(std::function<void()> then) {
    wait_frames(1, true, std::move(then));
}

void IntroScene::color_fade(const ColorFade& f) {
    // Quelle ist der Palettenpuffer (Field::palette, $7E6187), Ziel die sichtbaren Farben; die Farbzyklen schreiben
    // danach nur ihre eigenen Plätze neu.
    for (int i = 0; i < f.count; ++i) {
        const auto n = static_cast<std::size_t>((f.first + i) & 0xFF);
        field_->colors[n] = script::fade_color(field_->palette[n], f);
    }
    fade_at_ = f.at;
    fade_mixed_ = fade_mixed_ || (f.factor > 0 && f.factor < 0x100 && f.count > 0);
}

void IntroScene::set_layers(std::array<std::uint8_t, 4> v) {
    layers_ = v;
}

void IntroScene::change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()> then) {
    const int frames = measured(kMapLoadFrames, static_cast<std::uint32_t>(map));
    if (frames < 0) return vm_.fail("Kartenwechsel ohne gemessene Ladezeit");
    const FieldCarry carry = snes_->carry();
    const std::vector<std::uint8_t> vram = snes_->vram;
    for (std::size_t i = 0; i < field_->palette.size(); ++i)
        vm_.w16(kPaletteBuffer + 2 * static_cast<std::uint32_t>(i), field_->palette[i]);
    snes_.reset();
    field_.reset();
    load_map(map, carry, vram);
    reset_bg3_map();
    for (const std::uint16_t p : {script::kBoy, script::kDog})
        if (const std::uint16_t f = vm_.r16(p)) script::Figures::place(vm_, f, x, y);
    wait_frames(frames, true, [this, then] {
        resume_lag_ = true;
        then();
    });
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
    place_window();
}

void IntroScene::show_text(int id) {
    // $8CA198: der Setzer läuft im Befehl; je Pause und langsamer Glyphe ein innerer Durchlauf.
    sync_text_from_vm();
    writer_.emplace(text_, font_, text_raw(rom_, id), std::array<std::string, 0x30>{}, true);
    pause_left_ = 0;
    clear_waits_ = 0;
    const std::uint32_t at = (vm_.pc() & 0xFF0000) | u16((vm_.pc() & 0xFFFF) - 3);
    text_step_ = advance_text();
    if (text_step_ != TextStep::Done) return vm_.suspend();  // after_runner ruft den ersten inneren Durchlauf
    writer_.reset();
    if (const int lag = measured(kTextLagFrames, at); lag > 0) wait_frames(lag, true, {});
}

void IntroScene::clear_window(int width, int height, std::function<void()> then) {
    const int frames = window_clear_frames(width, height);
    if (frames == 0) return then();
    wait_frames(frames, true, std::move(then));
}

void IntroScene::clear_text() {
    // $8CB1AC setzt nur die Tilemap des Fensters zurück; die Kacheln mit dem letzten Text bleiben im VRAM stehen
    // (Abzug Prüfpunkt 27), bis MSGBOX sie wieder leert.
    text_open_ = false;
    clear_window_map();
}

IntroScene::TextStep IntroScene::advance_text() {
    // Pass: der Setzer ruft jetzt einen Durchlauf, Wait: er wartet ein Bild ohne Durchlauf (Leeren), Done: fertig.
    if (clear_waits_ > 0 && --clear_waits_ > 0) return TextStep::Wait;
    if (pause_left_ > 0 && --pause_left_ > 0) return TextStep::Pass;
    for (;;) {
        const TextStop s = writer_->next();
        sync_text_to_vm();
        switch (s) {
            case TextStop::End:
                return TextStep::Done;
            case TextStop::Pause:
                pause_left_ = writer_->pause_frames();
                if (pause_left_ > 0) return TextStep::Pass;
                break;
            case TextStop::Frame:
                return TextStep::Pass;
            case TextStop::Clear87:  // $8CA6B5 leert das Fenster ($8CB2F2)
                clear_waits_ = window_clear_frames(text_.width, text_.height);
                if (clear_waits_ > 0) return TextStep::Wait;
                break;
            case TextStop::Wait85:
            case TextStop::Page86:
            case TextStop::Full:  // Warten auf einen Knopf: kommt im Vorspann nicht vor, der Nachbau endet hier
                vm_.fail("Text wartet auf einen Knopf, im Vorspann ohne Nachbau");
                return TextStep::Done;
        }
    }
}

}  // namespace evermore

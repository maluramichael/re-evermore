#include "scene/intro.h"

#include <algorithm>
#include <utility>

#include "scene/hud.h"
#include "scene/party.h"
#include "script/main_loop.h"
#include "script/ops.h"
#include "script/text_box.h"
#include "text/dialogue.h"

namespace evermore {

using script::kApuCounter;
using script::kPaletteBuffer;
using script::kVolumeStep;
using script::u16;
using script::Vm;

namespace {

constexpr std::uint32_t kStartScriptPacked = 0x0061D4;  // $93:E1D4: Skript des neuen Spiels in Slot $28FC
constexpr std::uint32_t kSongTable = 0x8C87E0;          // $8C:87E0: Lied je Skriptwert ($8CDABF), negativ = keins
constexpr std::uint16_t kRunnerGuard = 0x1438;
constexpr std::uint16_t kPaletteHold = 0x22EB;
constexpr std::uint16_t kSoundHandle = 0x243B;  // Parameter des Kommandos $30 vor jedem Klang ($8CDA90)
constexpr std::uint16_t kLastSound = 0x0E51;
constexpr std::uint32_t kSoundTable = 0x8C8700;  // Wort je Klangnummer (Byte-Abstand), negativ = keins
constexpr std::uint16_t kParallaxX = 0x22FA, kParallaxY = 0x22FB, kParallaxSubX = 0x2417, kParallaxAddX = 0x241B;
// Fläche der HUD-Kästen auf BG3, die $8F87D4 und $8F8A20 im Spiegel $7F:C800 leeren (Zeilen 24-27, Spalten 3-30).
constexpr int kHudAreaRow = 24, kHudAreaRows = 4, kHudAreaCol = 3, kHudAreaCols = 28;
constexpr std::uint16_t kHudAreaEntry = 0x23FF;
constexpr std::uint16_t kSkipFigures = 0x143E;  // $FFFF: Durchlauf ohne Läufer und Figuren ($8EE41F)

// $8CB2F2: Breite * Höhe * 16 Byte Kacheln, je voller Block von $800 Byte ein Bild.
int window_clear_frames(int width, int height) {
    return (width * height * 16) >> 11;
}

// Die Schreibzugriffe des Laders $908E95 in den Spielzustand, nach Themen.
// Größe der Karte in Zellen ($08EE/$08F0), Kartengrenzen und der Raum der Figuren; die Zuschläge der Parallaxe auf 0.
void write_map_extent(Vm& vm, const Room& room) {
    vm.w16(script::kMapCells, static_cast<std::uint16_t>(room.width));
    vm.w16(script::kMapCells + 2u, static_cast<std::uint16_t>(room.height));
    script::set_map_bounds(
        vm, {0, 0, static_cast<std::uint16_t>(room.width * 16), static_cast<std::uint16_t>(room.height * 16)});
    // $908FDA: Figuren bleiben 14 Pixel vom linken und rechten, 7 vom oberen und unteren Kartenrand.
    constexpr std::uint16_t kMarginX = 0x0E, kMarginY = 0x07;
    vm.w16(script::kMoveBounds, kMarginX);
    vm.w16(script::kMoveBounds + 2u, kMarginY);
    vm.w16(script::kMoveBounds + 4u, u16(room.width * 16 - kMarginX));
    vm.w16(script::kMoveBounds + 6u, u16(room.height * 16 - kMarginY));
    for (const std::uint16_t a : {kParallaxSubX, u16(kParallaxSubX + 2), kParallaxAddX, u16(kParallaxAddX + 2)})
        vm.w16(a, 0);  // $908FFB
}

// Auslöserlisten und ihr Versatz (Bytes 0 und 1 des Raum-Blobs).
void write_map_triggers(Vm& vm, const Room& room) {
    vm.w16(script::kTriggerOffsetX, room.header[0]);
    vm.w16(script::kTriggerOffsetY, room.header[1]);
    vm.w16(script::kStepTriggerBytes, u16(room.step_triggers.bytes));
    write_u24(vm.mem, script::kStepTriggerList, room.step_triggers.address);
    vm.w16(script::kButtonTriggerBytes, u16(room.button_triggers.bytes));
    write_u24(vm.mem, script::kButtonTriggerList, room.button_triggers.address);
}

// Feste Werte jeder Karte: Kamera folgt (Ziel $FFFF) mit ihrem toten Bereich ($908ECB), Vorgaben der nächsten Figur.
void write_map_defaults(Vm& vm) {
    vm.w16(script::kCamTargetX, 0xFFFF);
    vm.w16(script::kCamTargetY, 0xFFFF);
    vm.w16(script::kCamSpeed, 0x0080);
    for (std::uint16_t i = 0; i < 4; ++i) vm.w16(u16(script::kCamNear + 2 * i), script::kCamNearDefault[i]);
    vm.w16(actors::kSpawnLevel, 0xFFFF);  // $908F24: Ebene und Feld +$40 der nächsten Figur wieder aus der Karte
    vm.w16(actors::kSpawnField40, 0xFFFF);
    for (std::uint16_t n = 1; n < actors::kNpcSlots; ++n)  // $908F2C: Zweitskripte der NPCs 2-5 leer
        vm.w16(u16(actors::kNpcScriptB + 2 * n), 0xFFFF);
}

// Parallaxe ($22FA/$22FB, Field::Parallax): der Lader setzt 0, dann die Anfangsroutine der Scrollart (Kopfbyte 8,
// Tabelle $908E77: $909A86, $909AAF, $909B40, $909B5D) vor dem ersten Durchlauf. Skripte ändern sie danach. false:
// Scrollart ohne Nachbau.
bool write_parallax_start(Vm& vm, const Room& room) {
    constexpr std::array<std::uint8_t, 4> kParallaxStart = {0x10, 0x10, 0x14, 0x0C};
    const int mode = room.header[8];
    if (mode >= static_cast<int>(kParallaxStart.size())) return false;
    vm.mem[kParallaxX] = kParallaxStart[static_cast<std::size_t>(mode)];
    vm.mem[kParallaxY] = kParallaxStart[static_cast<std::size_t>(mode)];
    vm.w16(script::kCamFraction, 0);  // $0F3A: im Mitschnitt nach jedem Laden 0
    return true;
}

}  // namespace

std::vector<std::uint8_t> IntroScene::start_memory(bool save_present) {
    std::vector<std::uint8_t> mem(script::kWramSize, 0);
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
                       int load_frame, const FieldCarry* carry)
    : rom_(rom),
      vm_(rom),
      actors_(rom),
      sprites_(rom),
      obj_pal_(rom),
      font_(read_font(rom, 0)),
      text_out_(rom),
      rooms_(std::move(rooms)),
      frame_(load_frame - 1),
      first_pass_frame_(load_frame + 1) {
    hud_ = read_hud_assets(rom);
    std::copy_n(memory.begin(), std::min(memory.size(), vm_.mem.size()), vm_.mem.begin());
    first_pass_tick_ = vm_.r32(script::kTick) + 1;
    script::install_common_ops(vm_, *this);
    // Bank $7F und Streaming-Puffer (Reste des Titels) aus carry, sonst aus dem Speicher (Abzug).
    FieldCarry first = carry ? *carry : carry_from_wram(vm_.mem);
    keep_previous_grid(first.bank7f);
    actors_.grid = [this] {
        if (!room_ || !field_) return CollisionGrid{prev_width_, prev_height_, prev_cells_, prev_stamps_, prev_base_};
        return CollisionGrid{room_->width, room_->height, field_->cells, room_->stamps, field_->record_base()};
    };
    install_actor_ops(vm_, actors_);
    // Neues Spiel ($808CC1): Variablen und Slotliste, Figurenlisten ($8FB15D), Junge und Hund ($8F803C).
    script::new_game(vm_);
    actors_.reset_new(vm_);
    new_party(vm_, actors_);
    // Der Lader ruft das HUD ($8F8979): ist es an, zeichnet $8F87D4 die Kästen und wartet nach jedem ein Bild
    // (Mitschnitt Bild 2645 und 2646). Die Fläche $23FF der Zeilen 24-27 steht danach im Spiegel (init_bg3), die
    // Kästen nur im VRAM, bis der erste Durchlauf das HUD wieder abschaltet ($83) und die Fläche neu hochlädt.
    if (hud_pass(vm_.mem) == HudDraw::Draw)
        first_pass_frame_ += static_cast<int>(boy_hud(vm_.mem).on) + static_cast<int>(dog_hud(vm_.mem).on);
    // VRAM und OBJ-Farben wie die Namenseingabe sie hinterlässt.
    init_obj_output(before);
    init_bg3(before);
    load_map(kFirstMap, std::move(first), before.vram);
    vm_.w16(script::kMainLoads, u16(vm_.r16(script::kMainLoads) + 1));  // $8EE4D6 nach dem Lader
    // Das Skript des neuen Spiels kommt in den ersten freien Slot ($28FC), das Kartenskript dahinter. Der Slot des
    // Titelskripts ($294B, schlafend bei $93:E753) bleibt belegt, steht aber nicht mehr in der Liste (Abzug von
    // Prüfpunkt 20 und erster Durchlauf im Mitschnitt).
    vm_.spawn(kStartScriptPacked);
    vm_.start_map(kFirstMap);
    apply_loader_output();
    compose(shown_);
}

void IntroScene::keep_previous_grid(std::span<const std::uint8_t> bank7f) {
    // Kollisionspuffer $7F:0000 der vorigen Karte mit ihrer Größe $08EE/$08F0: Raster (Wort je Zelle = Byteversatz
    // des Stempelsatzes), dahinter die Sätze zu 8 Byte mit dem Kollisionswort bei +4 (field_snes, load_bank7f). Hier
    // genügt jeder Satz im Abstand 8 ab dem Rest des Rasterendes, damit jeder Versatz einen Satz trifft.
    constexpr std::size_t kBank = 0x10000, kRecord = 8, kCollision = 4;
    if (bank7f.size() != kBank) return;
    prev_width_ = vm_.r16(script::kMapCells);
    prev_height_ = vm_.r16(script::kMapCells + 2u);
    const auto word = [&](std::size_t a) {
        return static_cast<std::uint16_t>(bank7f[a & 0xFFFF] | bank7f[(a + 1) & 0xFFFF] << 8);
    };
    const auto cells = static_cast<std::size_t>(prev_width_) * static_cast<std::size_t>(prev_height_);
    if (cells * 2 > kBank) return;
    prev_cells_.resize(cells);
    for (std::size_t i = 0; i < cells; ++i) prev_cells_[i] = word(2 * i);
    prev_base_ = static_cast<int>((cells * 2) % kRecord);
    prev_stamps_.resize(kBank / kRecord);
    for (std::size_t k = 0; k < prev_stamps_.size(); ++k)
        prev_stamps_[k].collision = word(static_cast<std::size_t>(prev_base_) + kRecord * k + kCollision);
}

void IntroScene::load_map(int map, FieldCarry carry, std::span<const std::uint8_t> vram_before) {
    // Ergebnis des Laders $908E95, soweit Skripte und Kamera es lesen.
    room_ = rooms_(map);
    if (!room_) return vm_.fail("Karte " + std::to_string(map) + " nicht geladen");
    field_.emplace(*room_);
    // Der Lader füllt im Palettenpuffer nur die Zeilen der Palettenfamilien der Karte; die übrigen behalten, was
    // vorher dort stand (Abzug Prüfpunkt 32: Zeile 7 noch vom Titel), die Farben im CGRAM nicht.
    for (std::size_t i = 16 * (1 + std::min(room_->families.size(), kRoomBgFamilies)); i < ObjPaletteSnes::kFirstColor;
         ++i)
        field_->palette[i] = vm_.r16(kPaletteBuffer + 2 * static_cast<std::uint32_t>(i));
    snes_.emplace(*field_, std::move(carry), vram_before);
    vm_.w16(script::kMap, static_cast<std::uint16_t>(map));
    write_map_extent(vm_, *room_);
    for (unsigned i = 0; i < 4; ++i) {
        vm_.mem[script::kMapLayers + i] = room_->header[4 + i];
        layers_[i] = room_->header[4 + i];  // der Lader schreibt sie auch in die Register ($90901E)
    }
    write_map_triggers(vm_, *room_);
    write_map_defaults(vm_);
    vm_.mem[script::kBrightness] = script::kForcedBlank | script::kFullBrightness;  // Lader in der Zwangsaustastung
    if (!write_parallax_start(vm_, *room_)) return vm_.fail("Scrollart ohne Nachbau");
    script::clear_map_variables(vm_);
    script::reset_text_windows(vm_);
    actors_.reset_map(vm_);
    vm_.w16(actors::kActiveLimit, 6);  // $908EB8
    request_gear_again(vm_);           // $908F3E
    // $90CBCD (aus $908F64): Merker der OBJ-Paletten leer. CGRAM-Füllung ($90CBCD), Palettenladen ($90D043) und
    // Sprite-Tabellen ($808E99 aus $9092A5) macht die SNES-Ausgabe, bevor sie das nächste Mal Figuren oder Farben
    // schreibt (apply_loader_output). Den Puffer liest sie jetzt, vor den Paletten der Gruppe.
    actors_.reset_palettes(vm_);
    request_loader_output();
    load_party_palettes(vm_, actors_);  // $90CC1F aus $9092A9 am Ende des Laders
}

std::vector<std::uint16_t> IntroScene::figures() const {
    std::vector<std::uint16_t> out;
    for (std::uint16_t f = vm_.r16(actors::kChain); f != 0 && out.size() < actors::kNpcCount + 2u;
         f = vm_.r16(f + actors::w(ActorWord::Next)))
        out.push_back(f);
    return out;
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
        apply_loader_output();
        sprites_.begin_frame();
        send_obj_colors();
        compose(shown_);
    }
    if (frame_ < first_pass_frame_) return;  // Lader von Karte 49, Bild abgeschaltet
    if (pass_rest_) {
        const std::function<void()> rest = std::move(pass_rest_);
        pass_rest_ = nullptr;
        rest();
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
    // Rest eines Durchlaufs nach dem Läufer: Figuren $8FAF5F (außer mit $143E = $FFFF, $8EE427), Blende $8EE5AE,
    // Karte $90983E mit Kamera. Der Verzug für den Zufallszug zählt die Bilder der Engine seit dem vorigen Durchlauf;
    // verlorene Takte des Originals gibt es hier nicht (docs/plan.md).
    if (vm_.r16(kSkipFigures) != 0xFFFF) {
        equip_party(vm_, actors_);
        actors_.tick_standing(vm_, std::max(1, frame_ - last_figure_frame_));
    }
    last_figure_frame_ = frame_;
    script::step_fade(vm_);
    volume_step();
    // HUD $8F8979: aus, wenn es gezeichnet war, die Fläche leeren; an und noch nicht gezeichnet, $8F87D4.
    switch (hud_pass(vm_.mem)) {
        case HudDraw::None:
            break;
        case HudDraw::Clear:
            text_out_.fill(kHudAreaRow, kHudAreaRows, kHudAreaCol, kHudAreaCols, kHudAreaEntry);
            break;
        case HudDraw::Draw:
            text_out_.fill(kHudAreaRow, kHudAreaRows, kHudAreaCol, kHudAreaCols, kHudAreaEntry);
            return draw_hud_boxes(0);
    }
    finish_pass();
}

void IntroScene::draw_hud_boxes(int next) {
    // $8F87D4: je Kasten (Junge, dann Hund) drei Zeilen aus der Vorlage, dann ein Bild Warten ($80858C); danach geht
    // der Durchlauf weiter.
    for (; next < 2; ++next) {
        const Field::Hud box = next == 0 ? boy_hud(vm_.mem) : dog_hud(vm_.mem);
        if (!box.on) continue;
        put_hud_box(box);
        pass_rest_ = [this, next] { draw_hud_boxes(next + 1); };
        return;
    }
    finish_pass();
}

void IntroScene::finish_pass() {
    field_->tick_objects();
    // Den Übertrag aus $90A6F4 in den Zufall baut die Engine nicht nach; der Zufall selbst hängt hier ohnehin an der
    // Leerlaufarbeit des Originals ($8F97C8, tests/test_intro.cpp).
    script::shake_camera(vm_);
    take_shake_source();
    script::move_camera(vm_);
    sync_field_camera();
    const int tile_changes = field_->tick_animation();
    // Farbzyklen $90D582, ausgesetzt, solange Bit 0 von $22EB steht ($90D58C).
    if (!(vm_.mem[kPaletteHold] & 1)) field_->tick_palettes();
    sync_window_mirror();
    snes_->stream(*field_);
    snes_->stamp(*field_);
    snes_->sync(*field_);
    // Anzeigeliste ($8FC5B3, $8096BA, $808FED) nach Figuren und Kachelanimation.
    ActorView view = FieldActors::view(vm_.mem);
    view.bg1_x = field_->layer_x[0];
    view.bg1_y = field_->layer_y[0];
    apply_loader_output();
    sprites_.compose(vm_.mem, view, Field::kAnimChangesPerTick - tile_changes, actors_.bolt_draws());
}

void IntroScene::take_shake_source() {
    if (!shake_source || vm_.r16(script::kShakeOn) == 0) return;
    if (const auto offset = shake_source(vm_.r32(script::kTick))) {
        vm_.w16(script::kShakeX, (*offset)[0]);
        vm_.w16(script::kShakeY, (*offset)[1]);
    }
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
    const int song = vm_.rom16(t);
    if (!(song & 0x8000)) vm_.w16(kSong, u16(song + 1));
    vm_.mem[kApuCounter] = 3;  // ponytail: Lied 0 (ohne $06) kommt im Vorspann nicht vor
    // Das Hochladen hält im Original die Hauptschleife an (NMI aus, je nach Lied 60-85 Bilder); verlorene Takte baut
    // die Engine nicht nach (docs/plan.md), der Befehl ist sofort fertig.
}

void IntroScene::send_apu(std::uint8_t cmd, std::uint16_t param) {
    // $8C84F1: der Zähler $9F läuft je Kommando eins weiter und überspringt 0 (Port 2; das Original wartet vorher, bis
    // der Treiber das vorige Kommando bestätigt hat).
    std::uint8_t& counter = vm_.mem[kApuCounter];
    counter = static_cast<std::uint8_t>(counter + 1);
    if (counter == 0) counter = 1;
    apu_.push_back({frame_, cmd, static_cast<std::uint8_t>(param), static_cast<std::uint8_t>(param >> 8)});
}

void IntroScene::sound(std::uint8_t id) {
    // $8CDA90: erst Kommando $30 mit $243B (danach 0), dann Kommando $04 mit dem Wort ab $8C:8700 + Nummer, wenn es
    // nicht negativ ist ($8C8662, das untere Byte auch nach $0E51).
    send_apu(0x30, vm_.r16(kSoundHandle));
    vm_.w16(kSoundHandle, 0);
    const std::uint32_t t = kSoundTable + id;
    const std::uint16_t v = vm_.rom16(t);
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
    waits_.push_back({true, [this, then] { then(); }});
    vm_.suspend();
}

void IntroScene::camera_placed() {
    // $9094B0 mit $90937E/$9093AF: Tilemaps ganz neu nach der Lage der Ebenen.
    sync_field_camera();
    sync_window_mirror();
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
    // Die OBJ-Farben rechnet die Figuren-Engine aus ihrem Teil des Palettenpuffers.
    if (f.first + f.count > ObjPaletteSnes::kFirstColor) {
        ColorFade obj = f;
        obj.first = std::max(f.first, ObjPaletteSnes::kFirstColor);
        obj.count = f.first + f.count - obj.first;
        actors_.color_fade(vm_, obj);
    }
}

void IntroScene::set_layers(std::array<std::uint8_t, 4> v) {
    layers_ = v;
}

void IntroScene::change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()> then) {
    // $8FB33F vor dem Lader $908E95; der Lader rechnet im Original 20-29 Bilder ohne Durchlauf, verlorene Takte baut
    // die Engine nicht nach.
    actors_.reset_figures(vm_);
    if (!vm_.error.empty()) return;
    const FieldCarry carry = snes_->carry();
    const std::vector<std::uint8_t> vram = snes_->vram;
    // BG-Farben 0-127 der Karte zurück in den Palettenpuffer; die OBJ-Zeilen dort führt die Figuren-Engine.
    for (std::size_t i = 0; i < ObjPaletteSnes::kFirstColor; ++i)
        vm_.w16(kPaletteBuffer + 2 * static_cast<std::uint32_t>(i), field_->palette[i]);
    snes_.reset();
    field_.reset();
    load_map(map, carry, vram);
    text_out_.reset_map(before_.vram);
    actors_.teleport_party(vm_, x, y);  // $8FB3E5 aus $8CDF91
    then();
}

// ---------------------------------------------------------------------------------------------------------------
// Textfenster
// ---------------------------------------------------------------------------------------------------------------
void IntroScene::sync_text_from_vm() {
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

void IntroScene::sync_text_to_vm() {
    using namespace script;
    vm_.w16(kTextWindows + kTextX, u16(text_.window.x));
    vm_.w16(kTextWindows + kTextY, u16(text_.window.y));
    vm_.w16(kTextWindows + kTextFlags, u16(text_.window.flags));
}

void IntroScene::text_box() {
    sync_text_from_vm();
    text_window_clear(text_.window);
    text_.open = true;
    text_out_.place(text_.window, placement());
}

void IntroScene::show_text(int id) {
    // $8CA198: der Setzer läuft im Befehl; je Pause und langsamer Glyphe ein innerer Durchlauf.
    sync_text_from_vm();
    writer_.emplace(text_.window, font_, text_raw(rom_, id), std::array<std::string, 0x30>{}, true);
    pause_left_ = 0;
    clear_waits_ = 0;
    text_step_ = advance_text();
    if (text_step_ != TextStep::Done) return vm_.suspend();  // after_runner ruft den ersten inneren Durchlauf
    writer_.reset();
}

void IntroScene::clear_window(int width, int height, std::function<void()> then) {
    const int frames = window_clear_frames(width, height);
    if (frames == 0) return then();
    wait_frames(frames, true, std::move(then));
}

void IntroScene::clear_text() {
    // $8CB1AC setzt nur die Tilemap des Fensters zurück; die Kacheln mit dem letzten Text bleiben im VRAM stehen
    // (Abzug Prüfpunkt 27), bis MSGBOX sie wieder leert.
    text_.open = false;
    text_out_.close(text_.window, placement());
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
                clear_waits_ = window_clear_frames(text_.window.width, text_.window.height);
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

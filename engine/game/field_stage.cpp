#include "game/field_stage.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "core/bytes.h"
#include "core/log_line.h"
#include "game/scene_carry.h"
#include "gfx/ppu.h"
#include "scene/actors.h"
#include "scene/effects.h"
#include "scene/hud.h"
#include "scene/pad.h"
#include "scene/wide_view.h"
#include "script/memory.h"
#include "sprite/actor.h"
#include "sprite/actor_word.h"

namespace evermore::game {
namespace {

constexpr int kCellPixels = 16;
// Rollen mit den Pfeiltasten: 2 Pixel je Bild, mit B 8. FieldSnes::stream lädt je Bild eine Zeile und eine Spalte
// zu 16 Pixeln nach, schneller darf die Kamera nicht fahren.
constexpr int kScrollSpeed = 2;
constexpr int kFastScrollSpeed = 8;
static_assert(kFastScrollSpeed <= kCellPixels);

// WRAM des Spiels (Bank $7E, Versatz im Abzug), wie tests/test_field.cpp.
// Spielerfigur ($0F44) und Liste der laufenden Ereignisskripte ($2F28, 0 = keins): ohne Skript steuert der Spieler
// (in allen Prüfpunkten des Vorspanns läuft ein Skript, ab 72-erste-spielbare-karte keins).
constexpr std::size_t kWramControlled = 0x0F44;

bool has_player(evermore::span<const std::uint8_t> wram) {
    return read_u16(wram, kWramControlled) != 0;
}
bool player_has_control(evermore::span<const std::uint8_t> wram) {
    return has_player(wram) && read_u16(wram, script::kList) == 0;
}

Field restored_field(const Room& room, evermore::span<const std::uint8_t> wram) {
    Field f(room);
    f.restore_from_wram(wram);
    return f;
}

// Karte und Ausgabe eines Abzugs, wie sie eine Szene davor hinterlassen hätte.
MapHandover from_dump(const GameData& data, const Room& room, evermore::span<const std::uint8_t> wram,
                      const PpuState& base) {
    MapHandover h{restored_field(room, wram), MapSnes(data.rom()), TextScreen{}, base};
    h.out.restore(h.field, wram, base);
    h.out.compose(h.field, wram[script::kBrightness], h.text, wram, h.shown);
    return h;
}

int clamp_camera(int v, int cells, int view) {
    return std::clamp(v, 0, std::max(0, cells * kCellPixels - view));
}

}  // namespace

FieldStage::FieldStage(const Room& room, const Start& start) : frame_(start.first_frame), start_(start) {
    Field field(room);
    field.set_camera(clamp_camera(start.camera_x, room.width, kSnesWidth),
                     clamp_camera(start.camera_y, room.height, kSnesHeight));
    FieldSnes out(field);
    view_.emplace(View{&room, std::move(field), std::move(out), std::nullopt, PpuState{}});
    view_->out.fill(view_->field);
    compose_view();
}

FieldStage::FieldStage(const GameData& data, const Room& room, int frame, evermore::span<const std::uint8_t> wram,
                       const PpuState& base, bool go_on)
    : frame_(frame) {
    start_.first_frame = frame;
    start_.song = start_.inherited_song = wram[ScriptMap::kSong];
    if (go_on ? has_player(wram) : player_has_control(wram)) {
        start_play(std::make_shared<const Entry>(Entry{&data,
                                                       {wram.begin(), wram.end()},
                                                       from_dump(data, room, wram, base),
                                                       frame,
                                                       start_.song,
                                                       false,
                                                       data.card()}));
        return;
    }
    Field field = restored_field(room, wram);
    if (const Field::Hud boy = boy_hud(wram); boy.on) field.hud = boy;
    start_.camera_x = field.camera_x();
    start_.camera_y = field.camera_y();
    // Zeichen wie im Abzug: dort liegen neben den Grafikslots der Karte auch Vorspann-Texte und Figurengrafik, die
    // FieldSnes nicht kennt; die Animationskanäle setzt restore_from_wram danach selbst.
    FieldSnes out(field);
    out.vram = base.vram;
    out.restore_from_wram(field, wram);
    out.fill(field);  // restore_from_wram füllt die Tilemaps nicht
    out.set_hud_assets(data.hud());
    view_.emplace(View{&room, std::move(field), std::move(out), base, PpuState{}});
    compose_view();
}

FieldStage::FieldStage(std::shared_ptr<const Entry> entry) : frame_(entry->frame) {
    start_.first_frame = entry->frame;
    start_play(std::move(entry));
}

FieldStage::FieldStage(const View& view, const Start& start, int frame) : view_(view), frame_(frame), start_(start) {}

void FieldStage::start_play(std::shared_ptr<const Entry> entry) {
    entry_ = std::move(entry);
    const GameData& data = *entry_->data;
    play_ = std::make_unique<ScriptMap>(
        data.rom(), [&data](int map) { return data.room(map); }, entry_->memory, entry_->map, entry_->frame,
        data.ring_tables(), data.name_entry(), data.flight());
    play_->recover_gaps();
    play_->set_save_ram(entry_->sram, [&data](const Sram& ram) { data.keep_save(ram); });
    start_.song = start_.inherited_song = entry_->inherited_song;
    handed_over_ = entry_->handed_over;
    if (const Entry::Teleport& t = entry_->teleport; t.map >= 0) play_->teleport(t.map, t.x, t.y);
}

std::unique_ptr<FieldStage> FieldStage::teleported(int map, std::uint16_t x, std::uint16_t y,
                                                   std::vector<std::uint8_t> memory) const {
    if (!play_) return nullptr;
    auto entry = std::make_shared<const Entry>(Entry{
        entry_->data, std::move(memory), play_->handover(), frame_, song(), true, entry_->data->card(), {map, x, y}});
    return std::unique_ptr<FieldStage>(new FieldStage(std::move(entry)));
}

void FieldStage::set_pass_seam(PassSeam seam, SearchSeam search) {
    pass_seam_ = std::move(seam);
    search_seam_ = std::move(search);
    if (!play_) return;
    play_->before_figures = pass_seam_;
    play_->actors().idle_search = search_seam_;
}

void FieldStage::set_god_mode(bool on) {
    god_mode_ = on;
    if (play_) play_->actors().god_mode = on;
}

void FieldStage::set_max_damage(bool on) {
    max_damage_ = on;
    if (play_) play_->actors().set_damage_cheat(on ? DamageCheat::On : DamageCheat::Off);
}

void FieldStage::set_walk_through_walls(bool on) {
    apply_wall_cheat(on, walk_through_walls_ && !on);
}

void FieldStage::apply_wall_cheat(bool on, bool resolve) {
    walk_through_walls_ = on;
    if (!play_) return;
    play_->set_walk_through_walls(on);
    if (resolve) {
        play_->resolve_walls();
        resolve_walls_ = true;
    }
}

SceneReport FieldStage::report() const {
    if (!play_) return {};
    const FieldActors& figures = play_->actors();
    const std::string& halt = play_->script().gap().empty() ? figures.error() : play_->script().gap();
    return {halt, figures.gaps(), figures.spared()};
}

std::unique_ptr<FieldStage> FieldStage::after_script(const GameData& data, const Room& room, int frame,
                                                     const SceneCarry& carry, const PpuState& base) {
    // Der Spielzustand als WRAM-Abbild mit Bank $7F, für den Fall ohne Karte und zur Prüfung der Figuren.
    std::vector<std::uint8_t> wram(carry.memory.begin(), carry.memory.end());
    wram.resize(script::kWramSize, 0);
    carry_to_wram(carry.field, wram);
    if (!actor_chain_valid(wram)) return nullptr;
    // Nur eine echte Übergabe (Karte und Ausgabe weitergereicht) zählt als solche.
    const bool same_map = carry.map && &carry.map->field.room() == &room && player_has_control(wram);
    if (!same_map) return std::make_unique<FieldStage>(data, room, frame, wram, base);
    const int song = wram[ScriptMap::kSong];
    auto entry =
        std::make_shared<const Entry>(Entry{&data, std::move(wram), *carry.map, frame, song, true, data.card()});
    return std::unique_ptr<FieldStage>(new FieldStage(std::move(entry)));
}

void FieldStage::step(std::uint16_t buttons) {
    ++frame_;
    if (play_) {
        inputs_.push_back({buttons, god_mode_, max_damage_, spell_target_width_, walk_through_walls_, resolve_walls_});
        resolve_walls_ = false;
        play_->set_spell_target_width(spell_target_width_);
        play_->step(buttons);
        // Alle kSnapshotEvery Bilder eine Kopie, sobald nichts aussteht: sonst spielte clone() die ganze Zeit nach.
        if (inputs_.size() >= kSnapshotEvery)
            if (std::unique_ptr<ScriptMap> c = play_->copy()) {
                base_ = std::move(c);
                inputs_.clear();
            }
        if (const std::string& e = play_->script().gap(); !e.empty() && !logged_) {
            log_line("Karte: Lücke im Skript in Bild " + std::to_string(frame_) + ": " + e);
            logged_ = true;
        }
        return;
    }
    // Ablauf eines Feldbilds wie $90983E (scene/field_snes.h): erst die NMI-Übertragung des Vorbilds, dann die
    // Feldlogik, Nachladen und Abgleich der Warteschlangen.
    // Konstruktoren setzen genau play_ oder view_. Hier ohne play_.
    // NOLINTBEGIN(bugprone-unchecked-optional-access)
    view_->out.nmi();
    view_->field.tick_animation();
    view_->field.tick_palettes();
    scroll(buttons);
    view_->out.stream(view_->field);
    view_->out.sync(view_->field);
    compose_view();
}

void FieldStage::scroll(std::uint16_t buttons) {
    const int speed = pressed(buttons, Pad::B) ? kFastScrollSpeed : kScrollSpeed;
    const int dx = (pressed(buttons, Pad::Right) ? speed : 0) - (pressed(buttons, Pad::Left) ? speed : 0);
    const int dy = (pressed(buttons, Pad::Down) ? speed : 0) - (pressed(buttons, Pad::Up) ? speed : 0);
    if (!dx && !dy) return;  // ohne Bewegung bleibt die Lage der Ebenen, wie sie ist (auch die aus dem Abzug)
    Field& field = view_->field;
    field.set_camera(clamp_camera(field.camera_x() + dx, view_->room->width, kSnesWidth),
                     clamp_camera(field.camera_y() + dy, view_->room->height, kSnesHeight));
}
// NOLINTEND(bugprone-unchecked-optional-access)

void FieldStage::compose_view() {
    // Aus einem Abzug bleibt der Rest des Bildes (Register, BG3, Figuren) wie dort; sonst baut die SNES-Ausgabe das
    // ganze Bild einer Kartenansicht.
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): without play_ the constructors set view_.
    View& v = *view_;
    if (v.base) {
        v.ppu = *v.base;
        v.out.write(v.field, v.ppu);
    } else {
        v.out.write_view(v.field, v.ppu);
    }
}

SceneExit FieldStage::exit() const {
    const GameOver* over = play_ ? play_->game_over() : nullptr;
    if (!over || over->phase != GameOver::Phase::Done) return SceneExit::None;
    return over->end == GameOver::End::NewGame ? SceneExit::Retry : SceneExit::Title;
}

std::shared_ptr<const SceneCarry> FieldStage::carry() const {
    if (exit() != SceneExit::Retry) return nullptr;
    return carry_for_retry(*play_);
}

std::optional<FieldLight> FieldStage::field_light() const {
    // The cave uses engine-authored lighting at presentation time, independently of the script and PPU state.
    constexpr int kOglinCaves = 75;
    constexpr int kLightAboveFeet = 12;
    if (!play_ || play_->map() != kOglinCaves || !play_->plain_field() || play_->game_over()) return std::nullopt;
    const auto mem = wram();
    const auto player = read_u16(mem, kWramControlled);
    if (player != script::kBoyEntity && player != script::kDogEntity) return std::nullopt;
    const Field& f = field();
    const int x = read_u16(mem, player + static_cast<std::size_t>(ActorWord::X));
    const int y = read_u16(mem, player + static_cast<std::size_t>(ActorWord::Y));
    return FieldLight{x - f.camera_x(), y - f.camera_y() - kLightAboveFeet};
}

std::optional<Image> FieldStage::wide_picture(const WideSpec& spec, std::uint8_t hidden_layers) const {
    if (!play_) return std::nullopt;
    if ((play_->ppu().regs.bgmode & 7) == 7) {  // Flug
        const WideLayout flight = wide_layout_within(spec.width, {spec.width, spec.width});
        return render_wide_flight(play_->ppu(), flight, hidden_layers);
    }
    if (!play_->plain_field()) return std::nullopt;
    const Field& f = field();
    const WideLayout layout = play_->wide_layout(spec.width);
    if (layout.width() == kSnesWidth) return std::nullopt;
    const evermore::span<const std::uint8_t> mem = wram();
    WideActors actors;
    actors.rom = entry_->data->rom();
    actors.list = FieldActors::actors(mem);
    actors.shots = play_->shot_sprites();
    if (spell_target_width_ > kSnesWidth) actors.effects = play_->side_draws();
    actors.parked = parked_actors(mem, SpriteRom(actors.rom));
    for (const HudFigure& h : FieldActors::hud_figures(mem)) {
        if (!h.visible) continue;
        SpriteDraw d;
        d.x = h.x;
        d.y = h.y;
        d.attr = h.attr;
        d.metasprite = h.metasprite;
        actors.hud.push_back(d);
    }
    actors.view = FieldActors::view(mem);
    actors.view.bg1_x = f.layer_x[0];
    actors.view.bg1_y = f.layer_y[0];
    return render_wide(
        {play_->ppu(), play_->field_snes(), f, layout, hidden_layers, &actors, spec.hud_inset, spec.ui_scale});
}

evermore::span<const std::uint8_t> FieldStage::wram() const {
    if (!play_) return {};
    return play_->script().mem;
}

evermore::span<const SoundCommand> FieldStage::sounds() const {
    if (!play_) return {};
    return play_->apu_commands();
}

std::unique_ptr<Scene> FieldStage::clone() const {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): without play_ the constructors set view_.
    if (!play_) return std::unique_ptr<Scene>(new FieldStage(*view_, start_, frame_));
    std::unique_ptr<FieldStage> copy(new FieldStage(entry_));
    if (base_) {
        copy->play_ = base_->copy();
        copy->base_ = base_;
        copy->frame_ = base_->frame();
    }
    copy->set_pass_seam(pass_seam_, search_seam_);
    for (const FrameInput& input : inputs_) {
        copy->set_god_mode(input.god_mode);
        copy->set_max_damage(input.max_damage);
        copy->set_spell_target_width(input.spell_target_width);
        copy->apply_wall_cheat(input.walk_through_walls, input.resolve_walls);
        copy->step(input.buttons);
    }
    copy->set_god_mode(god_mode_);
    copy->set_max_damage(max_damage_);
    copy->set_spell_target_width(spell_target_width_);
    copy->apply_wall_cheat(walk_through_walls_, resolve_walls_);
    return copy;
}

SceneInfo FieldStage::info() const {
    SceneInfo i;
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): Konstruktoren setzen genau play_ oder view_.
    i.map = play_ ? play_->map() : view_->room->index;
    i.has_camera = true;
    i.camera_x = field().camera_x();
    i.camera_y = field().camera_y();
    return i;
}

bool FieldStage::script_running() const {
    return play_ && play_->script().r16(script::kList) != 0;
}

int FieldStage::song() const {
    if (play_) return play_->song() ? play_->song() : start_.inherited_song;
    if (start_.song && frame_ >= start_.first_frame + start_.song_delay) return start_.song;
    return start_.inherited_song;
}

}  // namespace evermore::game

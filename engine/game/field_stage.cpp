#include "game/field_stage.h"

#include <algorithm>
#include <vector>

#include "core/bytes.h"
#include "gfx/ppu.h"
#include "scene/hud.h"
#include "scene/pad.h"
#include "script/main_loop.h"
#include "script/memory.h"
#include "sprite/actor.h"

namespace evermore::game {
namespace {

constexpr int kCellPixels = 16;
// Rollen mit den Pfeiltasten: 2 Pixel je Bild, mit B 8. FieldSnes::stream lädt je Bild eine Zeile und eine Spalte
// zu 16 Pixeln nach, schneller darf die Kamera nicht fahren.
constexpr int kScrollSpeed = 2;
constexpr int kFastScrollSpeed = 8;
static_assert(kFastScrollSpeed <= kCellPixels);

// WRAM des Spiels (Bank $7E, Versatz im Abzug), wie tests/test_field.cpp.
constexpr std::size_t kWramSong = 0x0E4D;
// Spielerfigur ($0F44) und Liste der laufenden Ereignisskripte ($2F28, 0 = keins): ohne Skript steuert der Spieler
// (in allen Prüfpunkten des Vorspanns läuft ein Skript, ab 72-erste-spielbare-karte keins).
constexpr std::size_t kWramControlled = 0x0F44, kWramScriptSlots = 0x2F28;

bool player_has_control(std::span<const std::uint8_t> wram) {
    return read_u16(wram, kWramControlled) != 0 && read_u16(wram, kWramScriptSlots) == 0;
}

Field restored_field(const Room& room, std::span<const std::uint8_t> wram) {
    Field f(room);
    f.restore_from_wram(wram);
    if (const Field::Hud boy = boy_hud(wram); boy.on) f.hud = boy;
    return f;
}

int clamp_camera(int v, int cells, int view) {
    return std::clamp(v, 0, std::max(0, cells * kCellPixels - view));
}

}  // namespace

FieldStage::FieldStage(const Room& room, const Start& start)
    : room_(room), field_(room), out_(field_), frame_(start.first_frame), start_(start) {
    field_.set_camera(clamp_camera(start.camera_x, room.width, kSnesWidth),
                      clamp_camera(start.camera_y, room.height, kSnesHeight));
    out_.fill(field_);
    compose();
}

FieldStage::FieldStage(const GameData& data, const Room& room, int frame, std::span<const std::uint8_t> wram,
                       const PpuState& base)
    : room_(room), field_(restored_field(room, wram)), out_(field_), base_(base), frame_(frame) {
    // Zeichen wie im Abzug: dort liegen neben den Grafikslots der Karte auch Vorspann-Texte und Figurengrafik, die
    // FieldSnes nicht kennt; die Animationskanäle setzt restore_from_wram danach selbst.
    out_.vram = base.vram;
    out_.restore_from_wram(field_, wram);
    out_.fill(field_);  // restore_from_wram füllt die Tilemaps nicht
    take_over(data, wram, base, nullptr);
}

FieldStage::FieldStage(const GameData& data, int frame, std::span<const std::uint8_t> wram, const PpuState& base,
                       const Field& map, const FieldSnes& map_out, const PlayerSnes& figures_out)
    : room_(map.room()), field_(map), out_(map_out), base_(base), frame_(frame) {
    // Das HUD zeichnet die Szene davor selbst (Vorspann: ins BG3-VRAM); hier führt es die Kartenausgabe.
    if (const Field::Hud boy = boy_hud(wram); boy.on) field_.hud = boy;
    take_over(data, wram, base, &figures_out);
}

// figures_out: SNES-Ausgabe der Figuren aus der Szene davor; ohne sie aus den Tabellen im WRAM und OAM/VRAM des Abzugs.
void FieldStage::take_over(const GameData& data, std::span<const std::uint8_t> wram, const PpuState& base,
                           const PlayerSnes* figures_out) {
    start_.first_frame = frame_;
    start_.camera_x = field_.camera_x();
    start_.camera_y = field_.camera_y();
    start_.song = wram[kWramSong];
    start_.inherited_song = start_.song;
    out_.set_hud_assets(data.hud());
    if (player_has_control(wram)) {
        wram_.assign(wram.begin(), wram.end());
        actors_.emplace(data.rom());
        if (figures_out) {
            sprites_.emplace(*figures_out);
        } else {
            sprites_.emplace(data.rom());
            sprites_->restore(wram, base.vram, base.oam);
        }
    }
    compose();
}

std::unique_ptr<FieldStage> FieldStage::after_script(const GameData& data, const Room& room, int frame,
                                                     const SceneCarry& carry, const PpuState& base) {
    // Die Figuren lesen ihren Stand wie aus einem WRAM-Abzug (Raster in Bank $7F); nur dafür kommen Spielzustand und
    // SNES-Ausgabe hier in ein Abbild.
    std::vector<std::uint8_t> wram(carry.memory.begin(), carry.memory.end());
    wram.resize(script::kWramSize, 0);
    carry_to_wram(carry.field, wram);
    if (!actor_chain_valid(wram)) return nullptr;
    const bool same_map = carry.map && carry.map_out && carry.figures_out && &carry.map->room() == &room;
    auto stage =
        same_map ? std::make_unique<FieldStage>(data, frame, wram, base, *carry.map, *carry.map_out, *carry.figures_out)
                 : std::make_unique<FieldStage>(data, room, frame, wram, base);
    if (same_map) stage->take_text(carry, wram);
    stage->handed_over_ = same_map;  // nur eine echte Übergabe (Karte und Ausgabe weitergereicht) zählt als solche
    return stage;
}

void FieldStage::take_text(const SceneCarry& carry, std::span<const std::uint8_t> wram) {
    if (!carry.text || !carry.text_out) return;
    text_ = carry.text;
    text_out_ = carry.text_out;
    text_place_ = window_placement(wram);
}

void FieldStage::step(std::uint16_t buttons) {
    ++frame_;
    text_live_ = true;
    if (actors_) return play(buttons);
    // Ablauf eines Feldbilds wie $90983E (scene/field_snes.h): erst die NMI-Übertragung des Vorbilds, dann die
    // Feldlogik, Nachladen und Abgleich der Warteschlangen.
    out_.nmi();
    field_.tick_animation();
    field_.tick_palettes();
    scroll(buttons);
    out_.stream(field_);
    out_.sync(field_);
    compose();
}

void FieldStage::scroll(std::uint16_t buttons) {
    const int speed = pressed(buttons, Pad::B) ? kFastScrollSpeed : kScrollSpeed;
    const int dx = (pressed(buttons, Pad::Right) ? speed : 0) - (pressed(buttons, Pad::Left) ? speed : 0);
    const int dy = (pressed(buttons, Pad::Down) ? speed : 0) - (pressed(buttons, Pad::Up) ? speed : 0);
    if (!dx && !dy) return;  // ohne Bewegung bleibt die Lage der Ebenen, wie sie ist (auch die aus dem Abzug)
    field_.set_camera(clamp_camera(field_.camera_x() + dx, room_.width, kSnesWidth),
                      clamp_camera(field_.camera_y() + dy, room_.height, kSnesHeight));
}

// Ein Bild mit Spielerfigur in der Reihenfolge der Hauptschleife ($8EE3EF): NMI-Übertragungen, Figuren ($8FAF5F mit
// Kamera $909E98), Feld ($90983E: Farbzyklen, Kachelanimation, Nachladen), Figurenausgabe ($8FC5B3, $808FED).
void FieldStage::play(std::uint16_t buttons) {
    script::count_pass(wram_);  // nach dem Zähler rechnen Skripte Wartezeiten
    out_.nmi();
    out_.latch_scroll(field_);
    sprites_->begin_frame();
    const CollisionGrid grid{room_.width, room_.height, field_.cells, room_.stamps, field_.record_base()};
    actors_->tick(wram_, buttons, grid);  // nach einem Fehler (actors()->error()) stehen die Figuren still
    field_.tick_palettes();
    const int changes = field_.tick_animation();
    field_.parallax.base = FieldActors::camera_frac(wram_);
    field_.set_camera(FieldActors::camera_x(wram_), FieldActors::camera_y(wram_));
    out_.stream(field_);
    out_.sync(field_);
    ActorView view = FieldActors::view(wram_);
    view.bg1_x = field_.layer_x[0];
    view.bg1_y = field_.layer_y[0];
    sprites_->compose(wram_, view, Field::kAnimChangesPerTick - changes);
    compose();
}

void FieldStage::compose() {
    // Aus einem Abzug bleibt der Rest des Bildes (Register, BG3, ohne Spielerfigur auch die Figuren) wie dort; sonst
    // baut die SNES-Ausgabe das ganze Bild einer Kartenansicht.
    if (base_) {
        ppu_ = *base_;
        if (text_out_ && text_live_) text_out_->write(ppu_, text_->window, text_place_);
        out_.write(field_, ppu_);
        if (sprites_) sprites_->write(ppu_);
    } else {
        out_.write_view(field_, ppu_);
    }
}

SceneInfo FieldStage::info() const {
    SceneInfo i;
    i.map = room_.index;
    i.has_camera = true;
    i.camera_x = field_.camera_x();
    i.camera_y = field_.camera_y();
    return i;
}

int FieldStage::song() const {
    if (start_.song && frame_ >= start_.first_frame + start_.song_delay) return start_.song;
    return start_.inherited_song;
}

}  // namespace evermore::game

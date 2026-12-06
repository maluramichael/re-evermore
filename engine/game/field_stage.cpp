#include "game/field_stage.h"

#include <algorithm>
#include <vector>

#include "core/bytes.h"
#include "gfx/ppu.h"
#include "scene/pad.h"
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
constexpr std::size_t kWramHudFlags = 0x0B29;  // Bit 0: HUD an ($CF9139)
constexpr std::size_t kWramHudCol = 0x051D, kWramHudRow = 0x051F;
constexpr std::size_t kWramBoy = 0x4E89;                // Figur des Jungen
constexpr std::size_t kBoyHp = 0x2A, kBoyStats = 0x60;  // Lebenspunkte, Zeiger auf den Werteblock
constexpr std::size_t kStatsMaxHp = 0x0F;
constexpr std::size_t kWramMask = 0x1FFF;
// Spielerfigur ($0F44) und Liste der laufenden Ereignisskripte ($2F28, 0 = keins): ohne Skript steuert der Spieler
// (in allen Prüfpunkten des Vorspanns läuft ein Skript, ab 72-erste-spielbare-karte keins).
constexpr std::size_t kWramControlled = 0x0F44, kWramScriptSlots = 0x2F28;

bool player_has_control(std::span<const std::uint8_t> wram) {
    return read_u16(wram, kWramControlled) != 0 && read_u16(wram, kWramScriptSlots) == 0;
}

Field restored_field(const Room& room, std::span<const std::uint8_t> wram) {
    Field f(room);
    f.restore_from_wram(wram);
    if (wram[kWramHudFlags] & 1) {
        const std::size_t stats = (read_u16(wram, kWramBoy + kBoyStats) + kStatsMaxHp) & kWramMask;
        f.hud = {true, read_u16(wram, kWramHudCol), read_u16(wram, kWramHudRow), read_u16(wram, kWramBoy + kBoyHp),
                 read_u16(wram, stats)};
    }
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
    start_.first_frame = frame;
    start_.camera_x = field_.camera_x();
    start_.camera_y = field_.camera_y();
    start_.song = wram[kWramSong];
    start_.inherited_song = start_.song;
    out_.set_hud_assets(data.hud());
    // Zeichen wie im Abzug: dort liegen neben den Grafikslots der Karte auch Vorspann-Texte und Figurengrafik, die
    // FieldSnes nicht kennt; die Animationskanäle setzt restore_from_wram danach selbst.
    out_.vram = base.vram;
    out_.restore_from_wram(field_, wram);
    out_.fill(field_);  // restore_from_wram füllt die Tilemaps nicht
    if (player_has_control(wram)) {
        wram_.assign(wram.begin(), wram.end());
        actors_.emplace(data.rom());
        sprites_.emplace(data.rom());
        sprites_->restore(wram, base.vram, base.oam);
    }
    compose();
}

std::unique_ptr<FieldStage> FieldStage::after_script(const GameData& data, const Room& room, int frame,
                                                     std::span<const std::uint8_t> memory, const FieldCarry& carry,
                                                     const PpuState& base) {
    // Field und FieldSnes lesen ihren Stand wie aus einem WRAM-Abzug (Raster in Bank $7F, Streaming-Puffer); nur für
    // dieses Lesen kommen Spielzustand und SNES-Ausgabe hier in ein Abbild.
    std::vector<std::uint8_t> wram(memory.begin(), memory.end());
    wram.resize(script::kWramSize, 0);
    carry_to_wram(carry, wram);
    if (!actor_chain_valid(wram)) return nullptr;
    auto stage = std::make_unique<FieldStage>(data, room, frame, wram, base);
    stage->handed_over_ = true;
    return stage;
}

void FieldStage::step(std::uint16_t buttons) {
    ++frame_;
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

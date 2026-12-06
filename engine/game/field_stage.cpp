#include "game/field_stage.h"

#include <algorithm>

#include "core/bytes.h"
#include "gfx/ppu_render.h"
#include "scene/pad.h"

namespace evermore::game {
namespace {

constexpr int kCellPixels = 16;
// Rollen mit den Pfeiltasten: 2 Pixel je Bild, mit B 8. FieldSnes::stream lädt je Bild eine Zeile und eine Spalte
// zu 16 Pixeln nach, schneller darf die Kamera nicht fahren.
constexpr int kScrollSpeed = 2;
constexpr int kFastScrollSpeed = 8;
static_assert(kFastScrollSpeed <= kCellPixels);

constexpr std::uint8_t kInidispFull = 0x0F;  // keine Austastung, volle Helligkeit
constexpr std::uint8_t kSpriteOffscreenY = 0xF0;
constexpr std::uint8_t kScreenBg12 = 0x03;  // TM/TS: nur BG1 und BG2

// WRAM des Spiels (Bank $7E, Versatz im Abzug), wie tests/test_field.cpp.
constexpr std::size_t kWramSong = 0x0E4D;
constexpr std::size_t kWramHudFlags = 0x0B29;  // Bit 0: HUD an ($CF9139)
constexpr std::size_t kWramHudCol = 0x051D, kWramHudRow = 0x051F;
constexpr std::size_t kWramBoy = 0x4E89;              // Figur des Jungen
constexpr std::size_t kBoyHp = 0x2A, kBoyStats = 0x60;  // Lebenspunkte, Zeiger auf den Werteblock
constexpr std::size_t kStatsMaxHp = 0x0F;
constexpr std::size_t kWramMask = 0x1FFF;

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

// Bildzustand für die Teile, die die Kartenszene nicht schreibt: Anzeige an, keine Figuren, Farbzeile 0 der Karte.
PpuState fresh_base(const Room& room) {
    PpuState s;
    s.regs.inidisp = kInidispFull;
    for (std::size_t i = 0; i < 128; ++i) s.oam[4 * i + 1] = kSpriteOffscreenY;
    std::copy(room.cgram[0].begin(), room.cgram[0].end(), s.cgram.begin());
    return s;
}

int clamp_camera(int v, int cells, int view) {
    return std::clamp(v, 0, std::max(0, cells * kCellPixels - view));
}

}  // namespace

FieldStage::FieldStage(const Room& room, const Start& start)
    : room_(room), field_(room), out_(field_), base_(fresh_base(room)), frame_(start.first_frame), start_(start) {
    field_.set_camera(clamp_camera(start.camera_x, room.width, kPpuWidth),
                      clamp_camera(start.camera_y, room.height, kPpuHeight));
    out_.fill(field_);
    compose();
}

FieldStage::FieldStage(const GameData& data, const Room& room, int frame, std::span<const std::uint8_t> wram,
                       const PpuState& base)
    : room_(room),
      field_(restored_field(room, wram)),
      out_(field_),
      base_(base),
      frame_(frame),
      from_dump_(true) {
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
    compose();
}

void FieldStage::step(std::uint16_t buttons) {
    ++frame_;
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
    field_.set_camera(clamp_camera(field_.camera_x() + dx, room_.width, kPpuWidth),
                      clamp_camera(field_.camera_y() + dy, room_.height, kPpuHeight));
}

void FieldStage::compose() {
    ppu_ = base_;
    out_.write(field_, ppu_);
    // Ohne Abzug liegt auf BG3 nichts Gültiges (Textfenster und HUD fehlen): nur die Kartenebenen zeigen.
    if (!from_dump_ && !field_.hud.on) {
        ppu_.regs.tm &= kScreenBg12;
        ppu_.regs.ts &= kScreenBg12;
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

#include "scene/flight_snes.h"

#include <algorithm>
#include <array>

namespace evermore {
namespace {

// VRAM-Byteadressen der festen Grafik und die für Sprites gesperrten Wortbereiche ($80C20D-$80C225).
constexpr std::size_t kGroundChars = 0x8000, kObjChars6000 = 0xC000, kObjChars6800 = 0xD000, kObjChars6C00 = 0xD800;
struct Words {
    std::uint16_t first, last;
};
constexpr std::array<Words, 2> kReserved = {{{0x6000, 0x65FF}, {0x6700, 0x6FFF}}};
// Radar im OAM-Schatten: elf Einträge ab Eintrag 45, ihre hohen Bits ($80D856-$80D87B). $0B1D = 0 blendet es aus
// ($80D7D2): die ersten zwei Einträge unter das Bild, die übrigen neun stehen rechts daneben (X ab 264).
constexpr std::size_t kRadarShadow = 45 * 4, kRadarHighBits = 512 + 11;
constexpr std::array<std::uint8_t, 2> kBelowScreen = {0x00, 0xE0};
constexpr std::array<std::uint8_t, 4> kRadarHidden = {0xEA, 0xFF, 0xFF, 0xAA};
// Eine Farbe der Radaranzeige, die beim Aufbau nach dem Bildzähler blinkt ($80D81F).
constexpr std::size_t kRadarColor = 0xC1;
// Jet in der Bildmitte, Priorität 3; der zweite Teil mit OBJ-Palette 1 ($80C82B-$80C87A).
constexpr std::uint16_t kJetX = 0x80, kJetY = 0x70;
constexpr std::array<std::uint8_t, Flight::kJetParts> kJetAttributes = {0x30, 0x32};
// Register des Flugs ($80C1B6-$80C1C7): Mode 7, Karte und Sprites, Farbaddition nur für die Sprites.
constexpr std::uint8_t kMode7 = 0x07, kMainScreen = 0x11, kSubScreen = 0x01, kColorMath = 0x10;

void put(std::vector<std::uint8_t>& vram, std::size_t at, const std::vector<std::uint8_t>& bytes) {
    std::copy(bytes.begin(), bytes.end(), vram.begin() + static_cast<std::ptrdiff_t>(at));
}

std::uint16_t radar_color(std::uint16_t nmi_count) {
    int v = nmi_count & 0x3F;
    if (v & 0x20) v ^= 0x3F;
    return wrap16(v << 5 | v);
}

}  // namespace

FlightSnes::FlightSnes(const FlightData& data, const PpuState& before, SpriteSnes& sprites, std::uint16_t nmi_count)
    : base_(before), radar_color_(radar_color(nmi_count)) {
    // Mode 7: je Wort unten die Karte, oben die Zeichen.
    for (std::size_t i = 0; i < data.tiles.size() && i < data.tilemap.size(); ++i) {
        base_.vram[2 * i] = data.tilemap[i];
        base_.vram[2 * i + 1] = data.tiles[i];
    }
    put(base_.vram, kGroundChars, data.ground_chars);
    base_.lines.clear();
    sprites.full_init();
    put(sprites.vram, kObjChars6000, data.obj_chars_6000);
    put(sprites.vram, kObjChars6800, data.obj_chars_6800);
    put(sprites.vram, kObjChars6C00, data.obj_chars_6c00);
    sprites.write_shadow(kRadarShadow, data.radar);
    hide_radar(sprites);
    sprites.finalize();
    for (const Words& w : kReserved) sprites.reserve(w.first, w.last);
}

void FlightSnes::hide_radar(SpriteSnes& sprites) const {
    sprites.write_shadow(kRadarHighBits, kRadarHidden);
    sprites.write_shadow(kRadarShadow, kBelowScreen);
    sprites.write_shadow(kRadarShadow + 4, kBelowScreen);
}

void FlightSnes::draw(const Flight& flight, SpriteSnes& sprites) const {
    hide_radar(sprites);
    for (int part = 0; part < Flight::kJetParts; ++part) {
        SpriteDraw d;
        d.x = kJetX;
        d.y = kJetY;
        d.attr = kJetAttributes[static_cast<std::size_t>(part)];
        d.metasprite = flight.jet(part);
        if (d.metasprite & 0xFFFF) sprites.compose(d);  // $9081BD
    }
    sprites.finalize();
}

void FlightSnes::compose(const Flight& flight, std::uint8_t inidisp, const SpriteSnes& sprites, PpuState& out) const {
    out = base_;
    sprites.write(out);
    out.cgram = flight.colors();
    out.cgram[kRadarColor] = radar_color_;
    const FlightView& v = flight.view();
    PpuRegs& r = out.regs;
    r.inidisp = inidisp;
    r.bgmode = kMode7;
    r.mosaic = 0;
    r.m7sel = 0;
    r.m7a = r.m7d = v.a;
    r.m7b = v.b;
    r.m7c = static_cast<std::int16_t>(-v.b);
    r.m7x = static_cast<std::int16_t>(v.center_x);
    r.m7y = static_cast<std::int16_t>(v.center_y);
    r.m7hofs = static_cast<std::int16_t>(v.scroll_x);
    r.m7vofs = static_cast<std::int16_t>(v.scroll_y);
    // $210D/$210E sind zugleich der Ausschnitt von BG1; BG3 steht auf 0 ($80BE09).
    r.hofs[0] = v.scroll_x;
    r.vofs[0] = v.scroll_y;
    r.hofs[2] = r.vofs[2] = 0;
    r.tm = kMainScreen;
    r.ts = kSubScreen;
    r.tmw = r.tsw = 0;
    r.cgadsub = kColorMath;
}

}  // namespace evermore

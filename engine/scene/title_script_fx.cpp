#include "scene/title_script_fx.h"

#include <algorithm>

namespace evermore {
namespace {

constexpr std::uint32_t kDirectionTable = 0x808B25;  // Anteil kleiner/großer Betrag * 64 -> Stufe (0 bis $20)
constexpr std::uint32_t kBoltSegments = 0xC9060A;    // je 7 Byte: Metasprite (24 Bit), dx, dy
constexpr std::uint16_t kSegmentStop = 12;           // kürzer als 12 Pixel zum Ziel: fertig ($91CAAC)
constexpr std::uint8_t kBoltPriority = 0x30;         // $90DFF8: Attribut | $30
constexpr int kMaxSegments = 64;                     // Glieder je Blitz; jedes Glied kommt 14 bis 15 Pixel weit

// $80AEDA: der kleinere Betrag mal 64 durch den größeren (nur die unteren Bytes, wie die Divisionseinheit sie
// bekommt), das Ergebnis indiziert die Tabelle; durch 0 liefert die Einheit $FFFF.
std::uint16_t direction_step(const SpriteRom& rom, std::uint16_t small, std::uint16_t big) {
    const auto dividend = static_cast<std::uint16_t>((small & 0xFF) << 6);
    const std::uint8_t divisor = static_cast<std::uint8_t>(big);
    const std::uint32_t q = divisor ? dividend / divisor : 0xFFFFu;
    return rom.byte(kDirectionTable + q);
}

}  // namespace

std::uint16_t title_direction(const SpriteRom& rom, std::int16_t dx, std::int16_t dy, std::uint16_t& adx,
                              std::uint16_t& ady) {
    // Acht Oktanten wie $80AEAB; der Vergleich der Beträge ist ein 16-Bit-CMP mit Blick auf das Vorzeichenbit.
    const auto below = [](std::uint16_t a, std::uint16_t b) { return static_cast<std::int16_t>(a - b) < 0; };
    adx = static_cast<std::uint16_t>(dx >= 0 ? dx : -dx);
    ady = static_cast<std::uint16_t>(dy >= 0 ? dy : -dy);
    std::uint16_t t = 0;
    if (dx >= 0 && dy >= 0) {
        if (below(ady, adx)) return direction_step(rom, ady, adx);
        t = direction_step(rom, adx, ady);
        return static_cast<std::uint16_t>(0x40 - t);
    }
    if (dx >= 0) {
        if (below(ady, adx)) return static_cast<std::uint16_t>(-direction_step(rom, ady, adx));
        return static_cast<std::uint16_t>(direction_step(rom, adx, ady) - 0x40);
    }
    if (dy >= 0) {
        if (below(ady, adx)) return static_cast<std::uint16_t>(0x80 - direction_step(rom, ady, adx));
        return static_cast<std::uint16_t>(direction_step(rom, adx, ady) + 0x40);
    }
    if (below(ady, adx)) return static_cast<std::uint16_t>(direction_step(rom, ady, adx) - 0x80);
    return static_cast<std::uint16_t>(-0x40 - direction_step(rom, adx, ady));
}

void TitleBolts::clear() {
    slots_ = {};
    next_ = 0;
}

void TitleBolts::spawn(const TitleBolt& b) {
    slots_[static_cast<std::size_t>(next_)] = b;
    slots_[static_cast<std::size_t>(next_)].active = true;
    next_ = (next_ + 1) % kSlots;
}

unsigned TitleBolts::palette_rows_in_use() const {
    unsigned rows = 0;
    for (const TitleBolt& b : slots_)
        if (b.active) rows |= 1u << b.palette;
    return rows;
}

void TitleBolts::tick(const SpriteRom& rom, script::Vm& vm, std::uint16_t cam_x, std::uint16_t cam_y,
                      std::vector<SpriteDraw>& out) {
    for (TitleBolt& b : slots_) {
        if (!b.active) continue;
        if (--b.life < 0) {
            b.active = false;  // $90DE9E
            continue;
        }
        // $90DFD5: alles in Bildschirmpixeln ($46/$48 laufender Punkt, $3E/$40 Ziel).
        auto x = static_cast<std::uint16_t>(b.x - cam_x), y = static_cast<std::uint16_t>(b.y - cam_y);
        const auto tx = static_cast<std::uint16_t>(b.target_x - cam_x);
        const auto ty = static_cast<std::uint16_t>(b.target_y - cam_y);
        // $91CA83: Glied berechnen ($91CA90), zeichnen ($809032), bis das Ziel nah ist. Das Original hat keine Grenze;
        // hier hält die VM an, wenn ein Blitz nicht ankommt (falsche Daten), statt ohne Ende Glieder anzuhängen.
        for (int n = 0;; ++n) {
            std::uint16_t adx = 0, ady = 0;
            const std::uint16_t dir =
                title_direction(rom, static_cast<std::int16_t>(tx - x), static_cast<std::int16_t>(ty - y), adx, ady);
            if (std::max(adx, ady) < kSegmentStop) break;
            if (n == kMaxSegments) {
                b.active = false;
                vm.fail("Blitz ohne Ende ($91CA83)");
                break;
            }
            // $91CAB3: Zufall mit gesetztem Übertrag; (r & $7F) >> 1 - $20 - Leihe, + Richtung + Übertrag, auf
            // Achtel gerundet.
            const std::uint16_t r = vm.rand(true);
            const unsigned half = (r & 0x7Fu) >> 1, carry = r & 1u;
            const int diff = static_cast<int>(half) - 0x20 - static_cast<int>(1 - carry);
            const unsigned no_borrow = diff >= 0 ? 1u : 0u;
            const unsigned step = ((static_cast<unsigned>(diff) & 0xFFFFu) + dir + no_borrow) & 0xF8u;
            const std::uint32_t entry = kBoltSegments + step - (step >> 3);  // 7 Byte je Achtelschritt
            SpriteDraw d;
            d.x = x;
            d.y = y;
            d.attr = static_cast<std::uint8_t>(b.palette << 1 | kBoltPriority);
            d.metasprite = rom.word(entry) | static_cast<std::uint32_t>(rom.byte(entry + 2)) << 16;
            out.push_back(d);
            x = static_cast<std::uint16_t>(x + rom.word(entry + 3));
            y = static_cast<std::uint16_t>(y + rom.word(entry + 5));
        }
    }
}

}  // namespace evermore

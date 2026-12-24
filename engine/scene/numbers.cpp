#include "scene/numbers.h"

#include <algorithm>

#include "core/bytes.h"
#include "re/optional.h"
#include "script/memory.h"
#include "sprite/actor_word.h"

namespace evermore {
namespace {

constexpr std::size_t kSlots = 0x0ECA, kSlotSize = 0x1B, kLastSlot = 3 * kSlotSize, kRing = 0x0F36;
constexpr std::size_t kTimer = 0x00, kScript = 0x02, kTarget = 0x04, kCount = 0x06, kSpacing = 0x07;
constexpr std::size_t kHeight = 0x08, kRise = 0x0D, kGlyph = 0x12, kValue = 0x17, kColor = 0x19;
constexpr int kMaxDigits = 5;
// Farbblende der Ziffern: Ausgangs- und Zielfarbe, Anteil und Schritt je Durchlauf; $0F52 ist die gezeigte Farbe.
constexpr std::size_t kShownColor = 0x0F52, kFrom = 0x0F54, kTo = 0x0F56, kAmount = 0x0F58, kStep = 0x0F5A;
constexpr std::uint16_t kFullAmount = 0x0100;
constexpr std::size_t kPass = 0x0B19, kCameraX = 0x0059, kCameraY = 0x005B;

// Skripte in Bank $90: Paare (Routine, Bilder) ab Zeiger + 4. Ab $D68E nimmt eine Zahl nichts mehr dazu.
constexpr std::uint32_t kScriptBank = 0x900000, kGlyphTable = 0x90D640, kGlyphBank = 0xCD0000;
constexpr std::uint16_t kNumberScript = 0xD67A, kMissScript = 0xD69E, kOldFrom = 0xD68E;
// Die Routinen der Schritte ($90:D6B0-$90:D766). Die ersten vier ($90:D6B2 bis $90:D706) stellen nur die Farbblende.
constexpr std::uint16_t kOwnColor = 0xD6B2, kFadeBlack = 0xD6E7, kFlashWhite = 0xD6F5, kFlashBack = 0xD706;
constexpr std::uint16_t kWait = 0xD6B0, kSpread = 0xD70E, kFly = 0xD71C, kGather = 0xD755;
constexpr std::uint8_t kMissGlyph = 0x1E, kMissRise = 0x14;
constexpr std::uint8_t kFirstRise[kMaxDigits] = {0x12, 0x14, 0x16, 0x11, 0x15};
// Große Werte haben größere Ziffern ($90D945).
constexpr std::uint16_t kMedium = 50, kBig = 150, kMediumShift = 0x0A, kBigShift = 0x14;
constexpr std::uint8_t kDrawAttributes = 0x36;  // Priorität 3, OBJ-Palette 3
constexpr int kBaseLift = 15;

std::uint16_t r16(evermore::span<const std::uint8_t> w, std::size_t at) {
    return peek_u16(w, at);
}
void w16(evermore::span<std::uint8_t> w, std::size_t at, std::uint16_t v) {
    write_u16(w, at, v);
}

void write_digits(evermore::span<std::uint8_t> w, std::size_t s) {
    const std::uint16_t value = r16(w, s + kValue);
    int digits[kMaxDigits] = {};
    int count = 0;
    for (std::uint16_t v = value; count == 0 || v != 0; v = static_cast<std::uint16_t>(v / 10))
        digits[count++] = v % 10;
    w[s + kCount] = static_cast<std::uint8_t>(count);
    for (int i = 0; i < count; ++i) w[s + kGlyph + i] = static_cast<std::uint8_t>(digits[count - 1 - i]);
    if (count < kMaxDigits) w[s + kGlyph + count] = 0xFF;
    // $90D945: die Addition läuft wortweise; bei den großen Ziffern auch die fünfte.
    if (value < kMedium) return;
    const std::uint16_t shift = value >= kBig ? kBigShift : kMediumShift;
    const auto both = static_cast<std::uint16_t>(shift << 8 | shift);
    w16(w, s + kGlyph, wrap16(r16(w, s + kGlyph) + both));
    w16(w, s + kGlyph + 2, wrap16(r16(w, s + kGlyph + 2) + both));
    if (value >= kBig) w[s + kGlyph + 4] = static_cast<std::uint8_t>(w[s + kGlyph + 4] + shift);
}

void start_slot(evermore::span<std::uint8_t> w, std::size_t s, std::uint16_t value) {
    w[s + kSpacing] = 0;
    if (value == kMissNumber) {
        w16(w, s + kScript, kMissScript);
        w[s + kCount] = 1;
        w[s + kGlyph] = kMissGlyph;
        w[s + kHeight] = 0;
        w[s + kRise] = kMissRise;
        return;
    }
    w16(w, s + kScript, kNumberScript);
    for (int i = 0; i < kMaxDigits; ++i) {
        w[s + kHeight + i] = 0;
        w[s + kRise + i] = kFirstRise[i];
    }
    write_digits(w, s);
}

// $90D71E-$90D744: jede Ziffer steigt mit abnehmendem Schwung und prallt unten ab.
void bounce(evermore::span<std::uint8_t> w, std::size_t s) {
    const int count = std::max<int>(1, w[s + kCount]);
    for (int i = 0; i < count && i < kMaxDigits; ++i) {
        const auto rise = static_cast<std::uint8_t>(w[s + kRise + i] - 1);
        w[s + kRise + i] = rise;
        const auto height = static_cast<std::uint8_t>(w[s + kHeight + i] + rise);
        w[s + kHeight + i] = height;
        if (height != 0) continue;
        const auto next = static_cast<std::uint8_t>(0xF9 - rise);
        w[s + kRise + i] = (next & 0x80) || next == 0 ? std::uint8_t{1} : next;
    }
}

// $90D76C: die Ziffern mittig über der Figur.
void draw(evermore::span<const std::uint8_t> w, const SpriteRom& rom, std::size_t s, std::vector<SpriteDraw>& draws) {
    const int count = std::max<int>(1, w[s + kCount]);
    const std::uint16_t target = r16(w, s + kTarget);
    const int spacing = w[s + kSpacing];
    const auto x = static_cast<std::uint16_t>(r16(w, target + static_cast<std::size_t>(ActorWord::X)) -
                                              (((count - 1) * spacing) >> 1) - r16(w, kCameraX));
    const std::uint16_t y = r16(w, target + static_cast<std::size_t>(ActorWord::Y));
    for (int i = 0; i < count && i < kMaxDigits; ++i) {
        SpriteDraw d;
        d.x = static_cast<std::uint16_t>(x + i * spacing);
        d.y = static_cast<std::uint16_t>(y - (w[s + kHeight + i] >> 2) - r16(w, kCameraY) + kBaseLift);
        d.attr = kDrawAttributes;
        d.metasprite = kGlyphBank | rom.word(kGlyphTable + 2u * w[s + kGlyph + i]);
        draws.push_back(d);
    }
}

// Die Routinen, die nur die Farbblende stellen (laufen im selben Durchlauf weiter). false: keine davon.
bool color_routine(evermore::span<std::uint8_t> w, std::size_t s, std::uint16_t routine) {
    const auto fade = [&](std::uint16_t to, std::uint16_t amount, std::uint16_t step) {
        w16(w, kTo, to);
        w16(w, kAmount, amount);
        w16(w, kStep, step);
        return true;
    };
    switch (routine) {
        case kOwnColor: {  // eigene Farbe; Zahlen anderer Farbe verschwinden
            const std::uint16_t color = r16(w, s + kColor);
            if (color != r16(w, kFrom)) {
                w16(w, kFrom, color);
                for (std::size_t o = 0; o <= kLastSlot; o += kSlotSize)
                    if (r16(w, kSlots + o + kColor) != color) w16(w, kSlots + o + kScript, 0);
            }
            return fade(color, 1, 0xFFFF);
        }
        case kFadeBlack:
            return fade(0, 0, 8);
        case kFlashWhite:
            return fade(0x7FFF, 0, 0x0010);
        case kFlashBack:
            w16(w, kStep, 0xFFF0);
            return true;
        default:
            return false;
    }
}

// Die Routinen, die einen Durchlauf lang laufen: bewegen, zeichnen, am Ende den Platz räumen.
void frame_routine(evermore::span<std::uint8_t> w, const SpriteRom& rom, std::size_t s, std::uint16_t routine,
                   std::vector<SpriteDraw>& draws) {
    switch (routine) {
        case kWait:
            return;
        case kSpread:  // die Ziffern gehen auseinander, in jedem zweiten Durchlauf einen Punkt
            if (!(r16(w, kPass) & 1)) ++w[s + kSpacing];
            break;
        case kFly:
            break;
        case kGather:  // sie laufen zusammen, in jedem zweiten Bild ($0100 zählt die NMIs); dann ist der Platz frei
            if (!(w[script::kNmiCount] & 1)) {
                --w[s + kSpacing];
                if (w[s + kSpacing] & 0x80) return w16(w, s + kScript, 0);
            }
            return draw(w, rom, s, draws);
        default:  // $90:D766 und Unbekanntes: frei
            return w16(w, s + kScript, 0);
    }
    bounce(w, s);
    draw(w, rom, s, draws);
}

void run_slot(evermore::span<std::uint8_t> w, const SpriteRom& rom, std::size_t s, std::vector<SpriteDraw>& draws) {
    bool advance = r16(w, s + kTimer) == 0;
    // Höchstens die Schritte eines Skripts, gegen ein kaputtes Abbild.
    for (int guard = 0; guard < 16; ++guard) {
        if (advance) {
            const std::uint16_t next = wrap16(r16(w, s + kScript) + 4);
            w16(w, s + kScript, next);
            w16(w, s + kTimer, rom.word(kScriptBank + next + 2u));
        }
        const std::uint16_t routine = rom.word(kScriptBank + r16(w, s + kScript));
        const bool go_on = color_routine(w, s, routine);
        if (!go_on) frame_routine(w, rom, s, routine, draws);
        w16(w, s + kTimer, wrap16(r16(w, s + kTimer) - 1));
        if (!go_on) return;
        advance = true;
    }
}

}  // namespace

void show_number(evermore::span<std::uint8_t> wram, std::uint16_t value, std::uint16_t color, std::uint16_t target) {
    for (int o = static_cast<int>(kLastSlot); o >= 0; o -= static_cast<int>(kSlotSize)) {
        const std::size_t s = kSlots + static_cast<std::size_t>(o);
        if (r16(wram, s + kTarget) != target || r16(wram, s + kColor) != color) continue;
        const std::uint16_t script = r16(wram, s + kScript);
        if (script == 0) continue;
        if (script < kOldFrom && !(r16(wram, s + kValue) & 0x8000)) {
            if (value & 0x8000) return;
            w16(wram, s + kValue, wrap16(r16(wram, s + kValue) + value));
            return write_digits(wram, s);
        }
        w16(wram, s + kScript, 0);
    }
    int ring = static_cast<int>(r16(wram, kRing)) - static_cast<int>(kSlotSize);
    if (ring < 0 || ring > static_cast<int>(kLastSlot)) ring = static_cast<int>(kLastSlot);
    w16(wram, kRing, static_cast<std::uint16_t>(ring));
    const std::size_t s = kSlots + static_cast<std::size_t>(ring);
    w16(wram, s + kTimer, 0);
    w16(wram, s + kTarget, target);
    w16(wram, s + kColor, color);
    w16(wram, s + kValue, value);
    start_slot(wram, s, value);
}

std::uint16_t mix_number_color(std::uint16_t from, std::uint16_t to, std::uint16_t amount) {
    const int a = amount & 0xFF;
    if (a == 0) return amount ? to : from;
    // Jeder Anteil in seiner Lage: Rot 0-31, Grün in Achteln, Blau in Vierteln (so rechnet das Original in 8 Bit).
    const auto part = [a](int f, int t, int round_down) {
        return t >= f ? f + ((a * (t - f)) >> 8) : (f | round_down) - ((a * (f - t)) >> 8);
    };
    const int red = part(from & 0x1F, to & 0x1F, 0);
    const int green = part((from & 0x3E0) >> 2, (to & 0x3E0) >> 2, 7) & 0xF8;
    const int blue = part((from >> 8) & 0x7C, (to >> 8) & 0x7C, 3) & 0x7C;
    return static_cast<std::uint16_t>(blue << 8 | green << 2 | red);
}

re::optional<std::uint16_t> tick_numbers(evermore::span<std::uint8_t> wram, const SpriteRom& rom,
                                         std::vector<SpriteDraw>& draws) {
    for (int o = static_cast<int>(kLastSlot); o >= 0; o -= static_cast<int>(kSlotSize)) {
        const std::size_t s = kSlots + static_cast<std::size_t>(o);
        if (r16(wram, s + kScript) != 0) run_slot(wram, rom, s, draws);
    }
    std::uint16_t amount = wrap16(r16(wram, kAmount) + r16(wram, kStep));
    if (amount & 0x8000) amount = 0;
    if (!cmp_negative(amount, kFullAmount)) amount = kFullAmount;
    if (amount == r16(wram, kAmount)) return re::nullopt;
    w16(wram, kAmount, amount);
    const std::uint16_t color = mix_number_color(r16(wram, kFrom), r16(wram, kTo), amount);
    if (color == r16(wram, kShownColor)) return re::nullopt;
    w16(wram, kShownColor, color);
    return color;
}

}  // namespace evermore

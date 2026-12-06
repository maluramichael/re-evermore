// Ausdrücke der Skript-VM ($8CEE44, Sprungtabelle $8CF442).
//
// Ein Ausdruck ist eine Bytefolge bis zum ersten Byte mit Bit 7. Der laufende Wert steht wie im Original in $02 (lo)
// und $04 (hi); hi entscheidet bei Vergleichen, Multiplikation und Division, ob ein lo mit Bit 15 negativ ist.
// Binäre Operatoren holen den linken Wert vom Stapel, den $29 dort ablegt (erst lo, dann hi). Viele Operatoren
// lassen hi stehen; das ist nachgebaut, weil spätere Vergleiche davon abhängen.
#include "script/vm.h"

#include <format>

namespace evermore::script {

namespace {
constexpr std::uint32_t kBitMask = 0x80A87E;  // $80:A87E: 01 02 04 .. 80

std::uint16_t u16(unsigned v) {
    return static_cast<std::uint16_t>(v);
}

// Vergleichswert ($8CEF6B): hi zählt nur, wenn lo negativ ist.
std::uint32_t wide(std::uint16_t lo, std::uint16_t hi) {
    return (static_cast<std::uint32_t>((lo & 0x8000) ? hi : 0) << 16) | lo;
}
}  // namespace

std::uint16_t Vm::pop() {
    if (stack_.empty()) {
        fail("Ausdruck: Stapel leer");
        return 0;
    }
    const std::uint16_t v = stack_.back();
    stack_.pop_back();
    return v;
}

std::uint16_t Vm::expr() {
    for (;;) {
        if (!error.empty()) return 0;
        const std::uint8_t b = fetch8();
        const std::uint8_t i = b & 0x7F;
        if (i == 0x00) return lo_;  // $8CEE63: endet ohne Blick auf Bit 7
        if (!expr_load(i) && !expr_arith(i) && !expr_compare(i) && !expr_special(i)) {
            fail(std::format("Ausdrucksbyte ${:02X} ohne Nachbau", b));
            return 0;
        }
        if (b & 0x80) return lo_;
    }
}

// Konstanten und Variablen ($30-$4F, $60-$6F, $01-$13)
bool Vm::expr_load(std::uint8_t i) {
    const auto local = [&](unsigned b) -> std::uint32_t { return u16(slot_ + kSlotLocals + b); };
    const auto bit_test = [&](std::uint32_t addr, unsigned bit) {
        lo_ = (rom8(kBitMask + bit) & mem[addr]) ? 1 : 0;
        hi_ = 0;
    };
    const auto signed_byte = [&](std::uint32_t addr) {  // $8CF1A2: hi in beiden Fällen $FFFF
        const std::uint16_t v = r16(addr);
        lo_ = (v & 0x80) ? u16(v | 0xFF00) : u16(v & 0xFF);
        hi_ = 0xFFFF;
    };
    const auto set = [&](std::uint16_t lo, std::uint16_t hi) {
        lo_ = lo;
        hi_ = hi;
    };
    if (i >= 0x30 && i <= 0x3F) {
        set(i & 0x0F, 0);
        return true;
    }
    if (i >= 0x60 && i <= 0x6F) {  // $8CEE7F
        set(u16(0x10 + (i & 0x0F)), 0);
        return true;
    }
    if (i >= 0x40 && i <= 0x4F) {
        set(u16(0xFFF0 | (i & 0x0F)), 0xFFFF);
        return true;
    }
    switch (i) {
        case 0x01:
            set(u16(0xFF00 | fetch8()), 0xFFFF);
            return true;
        case 0x02:
            set(fetch8(), 0);
            return true;
        case 0x03:
            set(fetch16(), 0xFFFF);
            return true;
        case 0x04:
            set(fetch16(), 0);
            return true;
        case 0x05: {
            const std::uint16_t a = fetch16();
            bit_test(kVarsA + (a >> 3u), a & 7u);
            return true;
        }
        case 0x0A: {
            const std::uint16_t a = fetch16();
            bit_test(kVarsB + (a >> 3u), a & 7u);
            return true;
        }
        case 0x0F: {
            const std::uint8_t a = fetch8();
            bit_test(local(a >> 3u), a & 7u);
            return true;
        }
        case 0x06:
            signed_byte(kVarsA + fetch16());
            return true;
        case 0x0B:
            signed_byte(kVarsB + fetch16());
            return true;
        case 0x10:
            signed_byte(local(fetch8()));
            return true;
        case 0x07:
            set(mem[kVarsA + fetch16()], 0);
            return true;
        case 0x0C:
            set(mem[kVarsB + fetch16()], 0);
            return true;
        case 0x11:
            set(mem[local(fetch8())], 0);
            return true;
        case 0x08:
            set(r16(kVarsA + fetch16()), 0xFFFF);
            return true;
        case 0x09:
            set(r16(kVarsA + fetch16()), 0);
            return true;
        case 0x0D:
            set(r16(kVarsB + fetch16()), 0xFFFF);
            return true;
        case 0x0E:
            set(r16(kVarsB + fetch16()), 0);
            return true;
        case 0x12:
            set(r16(local(fetch8())), 0xFFFF);
            return true;
        case 0x13:
            set(r16(local(fetch8())), 0);
            return true;
        default:
            return false;
    }
}

// Einstellige und binäre Rechnung ($14-$1D, $24-$29)
bool Vm::expr_arith(std::uint8_t i) {
    const auto binary = [&](auto f) {
        pop();  // hi des linken Werts verwirft das Original hier
        lo_ = u16(f(pop(), lo_));
        return true;
    };
    switch (i) {
        case 0x14:
            lo_ = lo_ ? 0 : 1;
            return true;
        case 0x15:
            lo_ = u16(~lo_);
            return true;
        case 0x16:
            lo_ = u16(0u - lo_);
            hi_ = 0xFFFF;
            return true;
        case 0x17:
            expr_mul();
            return true;
        case 0x18:
            expr_div();
            return true;
        case 0x1A:
            return binary([](unsigned l, unsigned r) { return l + r; });
        case 0x1B:
            return binary([](unsigned l, unsigned r) { return l - r; });
        case 0x1C:
            expr_shift(true);
            return true;
        case 0x1D:
            expr_shift(false);
            return true;
        case 0x24:
            return binary([](unsigned l, unsigned r) { return l & r; });
        case 0x25:
            return binary([](unsigned l, unsigned r) { return l | r; });
        case 0x26:
            return binary([](unsigned l, unsigned r) { return l ^ r; });
        case 0x27:
            return binary([](unsigned l, unsigned r) { return (l || r) ? 1u : 0u; });
        case 0x28:
            return binary([](unsigned l, unsigned r) { return (l && r) ? 1u : 0u; });
        case 0x29:
            stack_.push_back(lo_);
            stack_.push_back(hi_);
            return true;
        default:
            return false;
    }
}

// Vergleiche ($1E-$23): Ergebnis 0 oder 1, hi = 0
bool Vm::expr_compare(std::uint8_t i) {
    if (i < 0x1E || i > 0x23) return false;
    const std::uint16_t lh = pop(), ll = pop();
    bool v = false;
    if (i >= 0x22) {
        v = (ll == lo_) == (i == 0x22);  // $8CEF3D, $8CEF54
    } else {
        const std::uint32_t l = wide(ll, lh), r = wide(lo_, hi_);
        const bool l_below = (l - r) & 0x80000000u;  // 32-Bit-Subtraktion, Vorzeichen des Ergebnisses
        const bool r_below = (r - l) & 0x80000000u;
        if (i == 0x1E)
            v = l_below;  // <   $8CEF6B
        else if (i == 0x1F)
            v = r_below;  // >   $8CEFB1
        else if (i == 0x20)
            v = !r_below;  // <=  $8CEFD6
        else
            v = !l_below;  // >=  $8CEF8E
    }
    lo_ = v ? 1 : 0;
    hi_ = 0;
    return true;
}

// Zufall, Figuren, Slotfelder, Zähler ($2A-$2E, $50-$5C)
bool Vm::expr_special(std::uint8_t i) {
    const auto set = [&](unsigned lo, std::uint16_t hi) {
        lo_ = u16(lo);
        hi_ = hi;
        return true;
    };
    switch (i) {
        case 0x2A:
            return set(rand(), 0);
        case 0x2B:
            return set((static_cast<std::uint32_t>(rand()) * lo_) >> 16, 0);  // $8CF097: Zufall mal Bereich
        case 0x2D: {  // $8CF062: die Figur hält mindestens ein Skript
            const std::uint16_t x = r16(kLastNpc);
            if (r16(x + kEntityRefs) == 0) w16(x + kEntityRefs, 1);
            return set(x, 0);
        }
        case 0x2E:
            return set(r16(slot_ + kSlotEntity), 0);
        case 0x50:
            return set(r16(kBoy), 0);
        case 0x51:
            return set(r16(kDog), 0);
        case 0x52:
            return set(r16(kPlayer), 0);
        case 0x53: {  // die nicht gesteuerte Figur
            const std::uint16_t p = r16(kPlayer);
            return set(p ? (p ^ kBoyEntity ^ kDogEntity) : 0u, 0);
        }
        case 0x54:
            return set(r16(slot_ + kSlotEvents), 0);
        case 0x55:
            return set(r16(lo_), 0xFFFF);
        case 0x56:
            return set(mem[lo_], 0xFFFF);
        case 0x57:
            return set(r16(kPlayer) == r16(kDog) ? 1u : 0u, 0);
        case 0x58:
            return set(r16(kTick), 0);
        case 0x59:
            return set(r16(kTick + 2u), 0);
        case 0x5C: {  // $8CF075: Figur lebt, wenn +$2A größer als +$76
            const std::uint16_t y = lo_;
            return set((u16(r16(y + 0x2Au) - r16(y + 0x76u) - 1u) & 0x8000) ? 0u : 1u, 0);
        }
        default:
            return false;
    }
}

// $8CF24D: Betrag mal Betrag, untere 16 Bit; negativ zählt nur mit hi != 0
void Vm::expr_mul() {
    const std::uint16_t lh = pop(), ll = pop();
    int negatives = 0;
    std::uint16_t a = ll, c = lo_;
    if (lh != 0 && (ll & 0x8000)) {
        a = u16(0u - ll);
        ++negatives;
    }
    if (hi_ != 0 && (lo_ & 0x8000)) {
        c = u16(0u - lo_);
        ++negatives;
    }
    const std::uint16_t p = u16(static_cast<unsigned>(a) * c);
    lo_ = negatives == 1 ? u16(0u - p) : p;
    hi_ = negatives == 1 ? 0xFFFF : 0;
}

// $8CF2C5: Betrag durch Betrag; der Teiler geht nur mit 8 Bit in WRDIV, durch 0 ergibt $FFFF
void Vm::expr_div() {
    const std::uint16_t lh = pop(), ll = pop();
    bool negative = false;
    std::uint16_t a = ll, c = lo_;
    if ((lh & 0x8000) && (ll & 0x8000)) {
        a = u16(0u - ll);
        negative = true;
    }
    if ((hi_ & 0x8000) && (lo_ & 0x8000)) {
        c = u16(0u - lo_);
        negative = !negative;
    }
    const std::uint8_t d = static_cast<std::uint8_t>(c);
    const std::uint16_t q = d ? u16(a / d) : 0xFFFF;
    lo_ = negative ? u16(0u - q) : q;
    hi_ = negative ? 0xFFFF : 0;
}

// $8CEF06 (links), $8CEF17 (rechts). Um 0 geschoben bleibt lo stehen, also 0.
void Vm::expr_shift(bool left) {
    const std::uint16_t h = pop(), l = pop();
    hi_ = h;
    const unsigned n = lo_;
    if (n == 0) return;
    if (left) {
        lo_ = n >= 16 ? 0 : u16(l << n);
    } else if (h != 0 && (l & 0x8000)) {
        lo_ = n >= 16 ? 0xFFFF : u16((l >> n) | (0xFFFFu << (16 - n)));  // SEC; ROR
    } else {
        lo_ = n >= 16 ? 0 : u16(l >> n);
    }
}

}  // namespace evermore::script

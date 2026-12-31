// Script VM expressions ($8CEE44, jump table $8CF442).
//
// An expression is a byte sequence through the first byte with bit 7 set. As in the original, its current value is in
// $02 (lo) and $04 (hi); hi determines for comparisons, multiplication, and division whether lo is negative (bit 15).
// Binary operators get the left value from the stack, where $29 puts it (lo first, then hi). Many operators
// leave hi in place; this is reproduced because later comparisons depend on it.
#include "script/vm.h"

#include "core/format.h"

namespace evermore::script {

namespace {

// Comparison value ($8CEF6B): hi counts only when lo is negative.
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
    // In the original, pushed values are on the CPU stack; if one remains, the game crashes at RTL. Here
    // the VM stops with an error instead.
    stack_.clear();
    const auto done = [&] {
        if (!stack_.empty()) fail("Ausdruck: Stapel nicht leer");
        return lo_;
    };
    for (;;) {
        if (!error.empty()) return 0;
        const std::uint8_t b = fetch8();
        const std::uint8_t i = b & 0x7F;
        if (i == 0x00) return done();  // $8CEE63: ends without checking bit 7
        if (!expr_constant(i) && !expr_variable(i) && !expr_arith(i) && !expr_compare(i) && !expr_special(i)) {
            fail(evermore::format("Ausdrucksbyte ${:02X} ohne Nachbau", b));
            return 0;
        }
        if (b & 0x80) return done();
    }
}

// Constants ($30-$4F, $60-$6F) and immediate values ($01-$04)
bool Vm::expr_constant(std::uint8_t i) {
    const auto set = [&](unsigned lo, std::uint16_t hi) {
        lo_ = u16(lo);
        hi_ = hi;
        return true;
    };
    if (i >= 0x30 && i <= 0x3F) return set(i & 0x0F, 0);
    if (i >= 0x40 && i <= 0x4F) return set(0xFFF0 | (i & 0x0F), 0xFFFF);
    if (i >= 0x60 && i <= 0x6F) return set(0x10 + (i & 0x0F), 0);  // $8CEE7F
    switch (i) {
        case 0x01:
            return set(0xFF00 | fetch8(), 0xFFFF);
        case 0x02:
            return set(fetch8(), 0);
        case 0x03:
            return set(fetch16(), 0xFFFF);
        case 0x04:
            return set(fetch16(), 0);
        default:
            return false;
    }
}

// Variables ($05-$13): three groups ($2258 + word, $2834 + word, local + byte), each with five types: bit, signed byte
// (hi is $FFFF in both cases, $8CF1A2), byte, word with hi = $FFFF, word with hi = 0.
bool Vm::expr_variable(std::uint8_t i) {
    if (i < 0x05 || i > 0x13) return false;
    const unsigned group = (i - 0x05u) / 5, kind = (i - 0x05u) % 5;
    const std::uint16_t arg = group == 2 ? fetch8() : fetch16();
    const auto addr = [&](unsigned off) -> std::uint32_t {
        return group == 0 ? kVarsA + off : group == 1 ? kVarsB + off : u16(slot_ + kSlotLocals + off);
    };
    switch (kind) {
        case 0:
            lo_ = (rom8(kBitMask + (arg & 7u)) & mem[addr(arg >> 3u)]) ? 1 : 0;
            hi_ = 0;
            break;
        case 1: {
            const std::uint16_t v = r16(addr(arg));
            lo_ = (v & 0x80) ? u16(v | 0xFF00) : u16(v & 0xFF);
            hi_ = 0xFFFF;
            break;
        }
        case 2:
            lo_ = mem[addr(arg)];
            hi_ = 0;
            break;
        default:
            lo_ = r16(addr(arg));
            hi_ = kind == 3 ? 0xFFFF : 0;
            break;
    }
    return true;
}

// Unary and binary arithmetic ($14-$1D, $24-$29)
bool Vm::expr_arith(std::uint8_t i) {
    const auto binary = [&](auto f) {
        pop();  // the original discards hi of the left value here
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

// Comparisons ($1E-$23): result 0 or 1, hi = 0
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

// Random, actors, slot fields, counters ($2A-$2E, $50-$5C)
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
        case 0x2D: {  // $8CF062: the actor holds at least one script
            const std::uint16_t x = r16(kLastNpc);
            if (r16(x + kEntityRefs) == 0) w16(x + kEntityRefs, 1);
            return set(x, 0);
        }
        case 0x2C:  // $8CF040: selection in text window ($8CAB84); with no choices, keep the value
            return expr_answered(choose, lo_);
        case 0x2E:
            return set(r16(slot_ + kSlotEntity), 0);
        case 0x50:
            return set(r16(kBoy), 0);
        case 0x51:
            return set(r16(kDog), 0);
        case 0x52:
            return set(r16(kPlayer), 0);
        case 0x53: {  // the uncontrolled actor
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
        case 0x5A:    // $8CF3A3: buy ring of the shop, around the figure in the value before; 0 without a ring
        case 0x5B: {  // $8CF3E7: sell ring, the same way
            if (!shop_ring_) return false;
            const std::uint16_t keeper = lo_;
            const bool sell = i == 0x5B;
            set(0, 0);
            return expr_answered([this, sell](std::uint16_t k) { return shop_ring_(k, sell); }, keeper);
        }
        case 0x5C: {  // $8CF075: actor is alive when +$2A is greater than +$76
            const std::uint16_t y = lo_;
            return set((u16(r16(y + 0x2Au) - r16(y + 0x76u) - 1u) & 0x8000) ? 0u : 1u, 0);
        }
        default:
            return false;
    }
}

// A value the player gives: ask opens the menu for it, and the command runs again when answer() has come. If ask opens
// nothing, the value is what ask answered at once, else it stays as it is.
bool Vm::expr_answered(const std::function<bool(std::uint16_t)>& ask, std::uint16_t argument) {
    if (!answer_) {
        if (!ask) return false;
        if (ask(argument)) {
            redo_ = true;
            suspend();
            lo_ = hi_ = 0;
            return true;
        }
        if (!answer_) return true;
    }
    lo_ = *answer_;
    hi_ = 0;
    answer_.reset();
    return true;
}

// $8CF24D: magnitude times magnitude, low 16 bits; a negative value counts only when hi != 0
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

// $8CF2C5: magnitude divided by magnitude; only 8 bits of the divisor go into WRDIV, division by 0 gives $FFFF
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

// $8CEF06 (left), $8CEF17 (right). Shifting by 0 leaves lo unchanged, so the result is 0.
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

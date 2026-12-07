// Wegsuche der Spuren in der Leerlaufschleife $8F97C8: verlängern ($8FA47B: gerade und schräg aufs Ziel, an
// Hindernissen entlang drehen) und glätten ($8F9918, $8F9A77: gleiche Richtungen zusammenfassen, Ecken abschneiden).
// Die Adressen im Block X: Punkte ab $3BC9 + X, Ende $3BFF, Zeiger der Glättung $3C01, gemerkte Ecken $3C03-$3C0B,
// ihre Schenkel (Richtung, Länge) $3C0C, $3C0E, $3C10.
#include "scene/figure_ram.h"
#include "scene/steering.h"

#include "core/bytes.h"
#include "scene/actors.h"
#include "script/vm.h"

namespace evermore {

using namespace actors;
using script::u16;

namespace {
constexpr unsigned kPoint = 3;
constexpr std::uint16_t kFull = 0x30, kLate = 0x1B, kInsertLimit = 0x2D;  // Spur: höchstens 16 Punkte
constexpr std::uint16_t kGiveUp = 0x03E8;                                 // $3C16: nach 1000 Versuchen geradewegs
constexpr std::uint16_t kFlagDirectWalk = 0x0230, kFlagOnTarget = 0x0010, kFlagFound = 0x0020;
constexpr std::uint16_t kCornerA = 0x3C03, kCornerB = 0x3C06, kCornerC = 0x3C09;
constexpr std::uint16_t kLegA = 0x3C0C, kLegB = 0x3C0E, kLegC = 0x3C10;
constexpr std::uint16_t kSearchBlock = 0x3BC3, kSearchPhase = 0x3BC5;
}  // namespace

void ControlBlocks::search_next() {
    std::uint16_t x = u16(r16(kSearchBlock) + kControlStep);
    if (x >= kControlBlocksEnd) {
        w16(kSearchPhase, u16((r16(kSearchPhase) + 2) & 0x0E));
        x = 0;
    }
    w16(kSearchBlock, x);
    if (r16(kFollowFlags + x) & 0x0200) return;
    const std::uint16_t holder = r16(kControlUsed + x);
    if (holder == 0) return;
    w16(figure_ram::kDpControl, x);  // $8F9804
    if (!path_) return note("Wegsuche ohne Karte ($8F97C8)");
    FigureRef f(m_, holder);
    // Tabelle $8F9818: Phasen 0, 3 und 6 verlängern, die übrigen glätten.
    const unsigned phase = r16(kSearchPhase) / 2u;
    if (phase % 3 == 0) return extend(f, x);
    smooth(f, x);
}

void ControlBlocks::extend(FigureRef& f, std::uint16_t x) {
    // $8FA47B
    for (;;) {
        const std::uint16_t flags = r16(kFollowFlags + x);
        if ((flags & kFlagOnTarget) || x == r16(kFollowRead + x)) return;
        w16(kFollowFlags + x, u16(flags & ~kFlagFound));
        const std::uint16_t tries = u16(r16(kMotionStep + x) + 1);
        w16(kMotionStep + x, tries);
        if (tries == kGiveUp && x == f.get(ActorWord::Attached2)) {
            w16(kFollowFlags + x, u16(r16(kFollowFlags + x) | kFlagDirectWalk));
            return;
        }
        if (u16(x + kFull) != r16(kFollowRead + x)) break;
        if (u16(x + kLate) >= r16(kFollowWrite + x)) return;  // voll: erst neu, wenn die Glättung hinten steht
        reset_follow(f, x);
    }
    bool carry = true;
    script::random_step(m_, carry);  // $8FA4CF
    greedy(f, x);
}

void ControlBlocks::append(std::uint16_t& end, const PathCell& at) {
    m_[u16(kControlLink + end)] = at.x;
    m_[u16(kControlLink + end + 1)] = at.y;
    m_[u16(kControlLink + end + 2)] = at.level;
    end = u16(end + kPoint);
}

void ControlBlocks::greedy(FigureRef& f, std::uint16_t x) {
    // $8FA4D5: vom letzten Punkt abwechselnd schräg und gerade aufs Ziel, bis es erreicht ist oder nichts mehr geht.
    const std::uint8_t tx = m_[u16(kFollowAt + x)], ty = m_[u16(kFollowAt + 1u + x)];
    std::uint16_t end = r16(kFollowRead + x);
    PathCell at = point(end - kPoint);
    unsigned open = 3;  // Bit 0 schräg, Bit 1 gerade ($0A)
    std::uint16_t turn = 0;
    const PathWalker ways = walker(f.address());
    while (end != u16(x + kFull) && open != 0) {
        const PathCell before = at;
        const auto dx = static_cast<std::uint8_t>(tx - at.x), dy = static_cast<std::uint8_t>(ty - at.y);
        // Sind beide offen, entscheidet ein Zufallsbit, womit es anfängt.
        const bool slant = (open & 1) && !((open & 2) && (m_[script::kRng] & 2));
        open &= slant ? ~1u : ~2u;
        const std::uint8_t count = slant ? short_side(dx, dy) : side_difference(dx, dy);
        if (count == 0) continue;
        turn = slant ? diagonal(dx, dy) : long_axis(dx, dy);  // nur die Richtung ($0E, in 8 Bit)
        ways.walk(at, turn, count);
        if (at.x == before.x && at.y == before.y) continue;
        append(end, at);
        open |= slant ? 2u : 1u;
    }
    if ((at.x == tx && at.y == ty) || (r16(kFollowLast + x) & 0x8000)) {
        w16(kFollowLast + x, u16(at.x | at.y << 8));
        w16(kFollowLast + 1u + x, u16(at.y | at.level << 8));
        w16(kFollowFlags + x, u16((r16(kFollowFlags + x) & 0xF3F1) | turn));
        return commit(x, end);
    }
    follow_wall(f, x, point(r16(kFollowRead + x) - kPoint));
}

void ControlBlocks::follow_wall(FigureRef& f, std::uint16_t x, PathCell at) {
    // $8FA5EC: an der Wand entlang drehen, bis ein Schritt geht; die Drehfolge hängt am Block oder am Zufall.
    const std::uint16_t flags = r16(kFollowFlags + x);
    const unsigned table = (flags & 0x0400) ? 1u : (flags & 0x0800) ? 0u : (r16(script::kRng) & 0x8000) ? 2u : 3u;
    const auto& turns = path_->path.turns[table];
    const PathWalker ways = walker(f.address());
    unsigned direction = flags & 0x0E;
    for (std::size_t i = 0; i + 9 < turns.size(); ++i) {
        if (turns[i] & 0x8000) return reset_follow(f, x);
        direction = (turns[i] + direction) & 0x0E;
        if (!ways.one(at, static_cast<int>(direction))) continue;
        std::uint16_t next = u16((r16(kFollowFlags + x) & 0xFFF1) | direction);
        if (!(next & 0x0C00)) next |= turns[i + 9];
        w16(kFollowFlags + x, next);
        std::uint16_t end = r16(kFollowRead + x);
        append(end, at);
        return commit(x, end);
    }
    reset_follow(f, x);
}

void ControlBlocks::commit(std::uint16_t x, std::uint16_t end) {
    // $8FA6C1 mit $8FA725: neues Ende, die Glättung ab dem alten, dann $8FA6D4.
    const std::uint16_t old_end = r16(kFollowRead + x);
    w16(kFollowRead + x, end);
    if ((r16(kLegC + x) & 0x8000) || old_end <= r16(kFollowWrite + x)) {
        w16(kFollowWrite + x, old_end);
        smooth_setup(x);
    }
    follow_check(x);
}

void ControlBlocks::drop_point(std::uint16_t x, std::uint16_t at) {
    // $8F9DFA: den Punkt bei at entfernen (MVN), das Ende rückt 3 vor.
    const std::uint16_t end = u16(r16(kFollowRead + x) - kPoint);
    w16(kFollowRead + x, end);
    const int count = end - at;
    if (count <= 0) return;
    if (count > kInsertLimit) return note("Spur länger als 15 Punkte ($8F9E27, BRK)");
    for (int i = 0; i < count; ++i) m_[u16(kControlLink + at + i)] = m_[u16(kControlLink + at + kPoint + i)];
}

void ControlBlocks::insert_point(std::uint16_t x, std::uint16_t at) {
    // $8F9E28: ab at alles einen Punkt nach hinten (MVP), das Ende rückt 3 weiter.
    const std::uint16_t end = r16(kFollowRead + x);
    w16(kFollowRead + x, u16(end + kPoint));
    for (int i = end - at - 1; i >= 0; --i) m_[u16(kControlLink + at + kPoint + i)] = m_[u16(kControlLink + at + i)];
}

std::uint16_t ControlBlocks::leg(unsigned from, unsigned to) const {
    // Schenkel von Punkt from nach Punkt to: Richtung und Länge ($8FAA02 des Abstands from - to, umgedreht).
    const PathCell a = point(from), b = point(to);
    const Heading h = heading(static_cast<std::uint8_t>(a.x - b.x), static_cast<std::uint8_t>(a.y - b.y));
    return u16((h.direction ^ 8) | h.count << 8);
}

// Die drei Schenkel um den Punkt bei at lesen ($8F9939); false, wenn dabei ein überflüssiger Punkt entfiel.
bool ControlBlocks::load_legs(std::uint16_t x, std::uint16_t at) {
    const auto remember = [this, x](std::uint16_t where, unsigned from) {
        const PathCell p = point(from);
        m_[u16(where + x)] = p.x;
        m_[u16(where + 1 + x)] = p.y;
        m_[u16(where + 2 + x)] = p.level;
    };
    const auto drop = [this, x](unsigned cursor, unsigned gone) {
        w16(kFollowWrite + x, u16(cursor));
        drop_point(x, u16(gone));
        return false;
    };
    remember(kCornerB, at - 2 * kPoint);
    w16(kLegB + x, leg(at - 2 * kPoint, at - kPoint));
    if ((r16(kLegB + x) >> 8) == 0) return drop(at - kPoint, at - kPoint);
    if (u16(x + 2 * kPoint) >= at) {
        w16(kLegA + x, 0);
    } else {
        remember(kCornerA, at - 3 * kPoint);
        w16(kLegA + x, leg(at - 3 * kPoint, at - 2 * kPoint));
        if ((r16(kLegA + x) >> 8) == 0) return drop(at - kPoint, at - 2 * kPoint);
    }
    remember(kCornerC, at);
    w16(kLegC + x, leg(at, at - kPoint));
    if ((r16(kLegC + x) >> 8) == 0) {
        drop_point(x, at);
        return false;
    }
    return true;
}

void ControlBlocks::smooth_setup(std::uint16_t x) {
    // $8F9918: den nächsten Punkt suchen, an dem sich etwas kürzen lässt.
    for (;;) {
        if (u16(x + kPoint) >= r16(kFollowWrite + x)) w16(kFollowWrite + x, u16(x + 2 * kPoint));
        const std::uint16_t at = r16(kFollowWrite + x);
        if (at >= r16(kFollowRead + x)) return w16(kLegC + x, 0xFFFF);
        if (!load_legs(x, at)) continue;
        const std::uint8_t a = m_[u16(kLegA + x)], b = m_[u16(kLegB + x)], c = m_[u16(kLegC + x)];
        const auto bend = static_cast<std::uint8_t>((c ^ 9) - b);
        if (!(bend & 6)) {  // geradeaus weiter: die Ecke entfällt
            w16(kFollowWrite + x, u16(at - kPoint));
            drop_point(x, u16(at - kPoint));
            continue;
        }
        const unsigned turn = bend & 0x0E;
        std::uint8_t& length_a = m_[u16(kLegA + 1 + x)];
        std::uint8_t& length_b = m_[u16(kLegB + 1 + x)];
        if (!((turn + 2) & 0x0A)) length_b = 0;
        const bool opposite = (((b - a) & 0x0E) ^ turn) & 8;
        if (opposite) length_a = 0;
        if (opposite ? length_b == 0 : (length_a | length_b) == 0) {
            w16(kFollowWrite + x, u16(at + kPoint));
            continue;
        }
        const auto v = static_cast<std::uint8_t>((a ^ c) & b & 2);
        std::uint8_t& flags = m_[u16(kFollowFlags + x)];
        if (!v)
            flags &= 0x3F;
        else if (v & a)
            flags = static_cast<std::uint8_t>((flags | 0x80) & 0xBF);
        else
            flags = static_cast<std::uint8_t>((flags | 0x40) & 0x7F);
        return;
    }
}

void ControlBlocks::smooth(FigureRef& f, std::uint16_t x) {
    // $8F9A77
    while ((r16(kLegC + x) >> 8) == 0) {
        w16(kFollowWrite + x, u16(r16(kFollowWrite + x) + kPoint));
        smooth_setup(x);
    }
    if (r16(kLegC + x) & 0x8000) return;
    if (smooth_middle(f, x) || smooth_first(x, f.address())) return;
    // $8F9B99: den Zielpunkt eine Zelle näher an die Ecke holen.
    std::uint8_t& length_c = m_[u16(kLegC + 1 + x)];
    if (--length_c == 0) return;
    PathCell p = point(r16(kFollowWrite + x) - kPoint);
    walker(f.address()).walk(p, m_[u16(kLegC + x)] ^ 8, length_c);
    m_[u16(kCornerC + x)] = p.x;
    m_[u16(kCornerC + 1 + x)] = p.y;
    m_[u16(kCornerC + 2 + x)] = p.level;
}

// $8F9A92: ist der mittlere Schenkel länger als der letzte, die vordere Ecke heranziehen; sind beide gleich lang und
// der Weg von dort zum Ziel frei, ersetzt er die Ecke. true, wenn der Block danach neu angesetzt ist.
bool ControlBlocks::smooth_middle(FigureRef& f, std::uint16_t x) {
    const std::uint8_t length_c = m_[u16(kLegC + 1 + x)];
    std::uint8_t& length_b = m_[u16(kLegB + 1 + x)];
    const auto corner = [this, x](std::uint16_t where) {
        return PathCell{m_[u16(where + x)], m_[u16(where + 1 + x)], m_[u16(where + 2 + x)]};
    };
    if (length_c > length_b) return false;
    PathCell b = corner(kCornerB);
    if (length_c < length_b) {
        do {
            step_blind(b, m_[u16(kLegB + x)], path_->grid);
            --length_b;
        } while (length_b > length_c);
        m_[u16(kCornerB + x)] = b.x;
        m_[u16(kCornerB + 1 + x)] = b.y;
        m_[u16(kCornerB + 2 + x)] = b.level;
    }
    const PathCell target = corner(kCornerC);
    if (length_b != length_c || !walker(f.address()).line(b, target)) return false;
    if (u16(x + kInsertLimit) < r16(kFollowRead + x)) {
        reset_follow(f, x);
        return true;
    }
    insert_point(x, r16(kFollowWrite + x));
    std::uint16_t at = u16(r16(kFollowWrite + x) - kPoint);
    append(at, b);
    append(at, target);
    smooth_setup(x);
    return true;
}

// $8F9B17: die hintere Ecke heranziehen; ist der Weg von ihr zum Ziel frei, entfallen zwei Punkte.
bool ControlBlocks::smooth_first(std::uint16_t x, std::uint16_t holder) {
    PathCell a{m_[u16(kCornerA + x)], m_[u16(kCornerA + 1 + x)], m_[u16(kCornerA + 2 + x)]};
    std::uint8_t& length_a = m_[u16(kLegA + 1 + x)];
    const std::uint8_t flags = m_[u16(kFollowFlags + x)];
    std::uint8_t have = 0, need = 0;
    for (;;) {
        need = static_cast<std::uint8_t>((flags & 0x40) ? length_a << 1 : length_a);
        have = m_[u16(kLegC + 1 + x)];
        if (flags & 0x80) have = static_cast<std::uint8_t>(have << 1);
        if (have >= need) break;
        step_blind(a, m_[u16(kLegA + x)], path_->grid);
        --length_a;
    }
    m_[u16(kCornerA + x)] = a.x;
    m_[u16(kCornerA + 1 + x)] = a.y;
    m_[u16(kCornerA + 2 + x)] = a.level;
    const PathCell target{m_[u16(kCornerC + x)], m_[u16(kCornerC + 1 + x)], m_[u16(kCornerC + 2 + x)]};
    if (have != need || !walker(holder).line(a, target)) return false;
    std::uint16_t at = u16(r16(kFollowWrite + x) - 2 * kPoint);
    w16(kFollowWrite + x, at);
    append(at, a);
    append(at, target);
    smooth_setup(x);
    return true;
}

}  // namespace evermore

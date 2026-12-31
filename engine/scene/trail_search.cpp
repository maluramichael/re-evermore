// Trail pathfinding in idle loop $8F97C8: extend ($8FA47B: approach the target in straight and diagonal steps,
// turning around obstacles) and smooth ($8F9918, $8F9A77: combine like directions and cut corners). Addresses in
// block X: points from $3BC9 + X, end $3BFF, smoothing pointer $3C01, remembered corners $3C03-$3C0B, and their
// segments (direction and length) $3C0C, $3C0E, $3C10.
#include "scene/steering.h"

#include "core/bytes.h"
#include "scene/actors.h"
#include "script/vm.h"

namespace evermore {

using namespace actors;
using script::u16;

namespace {
constexpr unsigned kPoint = 3;
constexpr std::uint16_t kFull = 0x30, kLate = 0x1B, kInsertLimit = 0x2D;  // Trail holds up to 16 points
constexpr std::uint16_t kGiveUp = 0x03E8;                                 // $3C16: go straight after 1000 attempts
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
    use(x);  // $8F9804
    if (!path_) return note("Wegsuche ohne Karte ($8F97C8)");
    FigureRef f(m_, holder);
    // Table $8F9818: phases 0, 3 and 6 extend, all others smooth.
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
        // A full trail waits for smoothing to reach the end before growing again.
        if (u16(x + kLate) >= r16(kFollowWrite + x)) return;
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
    // $8FA4D5: alternate diagonal and straight steps from the last point until reaching the target or getting
    // stuck.
    const std::uint8_t tx = m_[u16(kFollowAt + x)], ty = m_[u16(kFollowAt + 1u + x)];
    std::uint16_t end = r16(kFollowRead + x);
    PathCell at = point(end - kPoint);
    unsigned open = 3;  // Bit 0 diagonal, bit 1 straight ($0A)
    std::uint16_t turn = 0;
    const PathWalker ways = walker(f.address());
    while (end != u16(x + kFull) && open != 0) {
        const PathCell before = at;
        const auto dx = static_cast<std::uint8_t>(tx - at.x), dy = static_cast<std::uint8_t>(ty - at.y);
        // When both are open, a random bit picks which goes first.
        const bool slant = (open & 1) && !((open & 2) && (m_[script::kRng] & 2));
        open &= slant ? ~1u : ~2u;
        const std::uint8_t count = slant ? short_side(dx, dy) : side_difference(dx, dy);
        if (count == 0) continue;
        turn = slant ? diagonal(dx, dy) : long_axis(dx, dy);  // Direction only ($0E, in 8 bits)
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
    // $8FA5EC: turn along the wall until a step is possible. Turn order comes from the block or RNG.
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
    // $8FA6C1 with $8FA725: set the new end, resume smoothing at the old end, then $8FA6D4.
    const std::uint16_t old_end = r16(kFollowRead + x);
    w16(kFollowRead + x, end);
    if ((r16(kLegC + x) & 0x8000) || old_end <= r16(kFollowWrite + x)) {
        w16(kFollowWrite + x, old_end);
        smooth_setup(x);
    }
    follow_check(x);
}

void ControlBlocks::drop_point(std::uint16_t x, std::uint16_t at) {
    // $8F9DFA: remove the point at `at` (MVN), moving the end 3 bytes earlier.
    const std::uint16_t end = u16(r16(kFollowRead + x) - kPoint);
    w16(kFollowRead + x, end);
    const int count = end - at;
    if (count <= 0) return;
    if (count > kInsertLimit) return note("Spur länger als 15 Punkte ($8F9E27, BRK)");
    for (int i = 0; i < count; ++i) m_[u16(kControlLink + at + i)] = m_[u16(kControlLink + at + kPoint + i)];
}

void ControlBlocks::insert_point(std::uint16_t x, std::uint16_t at) {
    // $8F9E28: shift all points starting at `at` back by one point (MVP), advancing the end by 3 bytes.
    const std::uint16_t end = r16(kFollowRead + x);
    w16(kFollowRead + x, u16(end + kPoint));
    for (int i = end - at - 1; i >= 0; --i) m_[u16(kControlLink + at + kPoint + i)] = m_[u16(kControlLink + at + i)];
}

std::uint16_t ControlBlocks::leg(unsigned from, unsigned to) const {
    // Segment from point `from` to point `to`: direction and length ($8FAA02 of the difference from - to,
    // reversed).
    const PathCell a = point(from), b = point(to);
    const Heading h = heading(static_cast<std::uint8_t>(a.x - b.x), static_cast<std::uint8_t>(a.y - b.y));
    return u16((h.direction ^ 8) | h.count << 8);
}

// Read the three segments around the point at `at` ($8F9939). Return false if a redundant point was removed.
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
    // $8F9918: find the next point where the trail can be shortened.
    for (;;) {
        if (u16(x + kPoint) >= r16(kFollowWrite + x)) w16(kFollowWrite + x, u16(x + 2 * kPoint));
        const std::uint16_t at = r16(kFollowWrite + x);
        if (at >= r16(kFollowRead + x)) return w16(kLegC + x, 0xFFFF);
        if (!load_legs(x, at)) continue;
        const std::uint8_t a = m_[u16(kLegA + x)], b = m_[u16(kLegB + x)], c = m_[u16(kLegC + x)];
        const auto bend = static_cast<std::uint8_t>((c ^ 9) - b);
        if (!(bend & 6)) {  // The path continues straight, so the corner can be removed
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
    // $8F9B99: bring the target point one cell closer to the corner.
    std::uint8_t& length_c = m_[u16(kLegC + 1 + x)];
    if (--length_c == 0) return;
    PathCell p = point(r16(kFollowWrite + x) - kPoint);
    walker(f.address()).walk(p, m_[u16(kLegC + x)] ^ 8, length_c);
    m_[u16(kCornerC + x)] = p.x;
    m_[u16(kCornerC + 1 + x)] = p.y;
    m_[u16(kCornerC + 2 + x)] = p.level;
}

// $8F9A92: if the middle segment is longer than the last, pull in the front corner. If both are the same length and
// the path from there to the target is clear, the new point replaces the corner. Return true if the block then
// restarts.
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

// $8F9B17: pull in the back corner. If its path to the target is clear, remove two points.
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

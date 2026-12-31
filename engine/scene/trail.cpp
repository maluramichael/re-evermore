// Follow a steering block's trail ($8F9BD5/$8F9BE4, $8FAB43) and measure its length ($8FAABC). Pathfinding builds
// and smooths the trail (trail_search.cpp).
#include "scene/figure_ram.h"
#include "scene/steering.h"

#include "core/bytes.h"
#include "scene/actors.h"
#include "script/vm.h"

namespace evermore {

using namespace actors;
using script::u16;

namespace {
constexpr std::uint16_t kFlagDirect = 0x0200, kFlagFound = 0x0020;  // $3C12: direct movement, path found
constexpr std::uint16_t kStateSteered = 0x0800;                     // +$10 Bit 11
constexpr std::uint16_t kFlagsOnPath = 0x0004;                      // +$12 bit 2: no cell effect
constexpr std::uint16_t kSpeedAlwaysTurn = 0x0004;                  // +$16
using figure_ram::kOldFlags;
constexpr std::uint16_t kTurnBits = 0x0E96;  // Random bits for direct movement ($8FAB4D)
constexpr std::size_t kAnimWait = 0x0E;      // +$0E: animation wait counter
constexpr unsigned kPoint = 3;               // Cell x, cell y, level

// $8F9CD3: direction of a diagonal segment toward the target. Any remainder along one axis is walked straight.
std::uint8_t slant_aim(std::uint8_t dx, std::uint8_t dy) {
    const auto negative = [](std::uint8_t v) { return (v & 0x80) != 0; };
    const auto minus = [](std::uint8_t v) { return static_cast<std::uint8_t>(0x100 - v); };
    if (dx == 0) return negative(dy) ? 0x00 : 0x08;
    if (negative(dx)) {
        if (dy == 0) return 0x0C;
        if (negative(dy)) return dy < dx ? 0x00 : (dy == dx ? 0x0E : 0x0C);
        const std::uint8_t up = minus(dy);
        return up == dx ? 0x0A : (up >= dx ? 0x0C : 0x08);
    }
    if (dy == 0) return 0x04;
    if (!negative(dy)) return dy == dx ? 0x06 : (dy >= dx ? 0x08 : 0x04);
    const std::uint8_t down = minus(dy);
    return down == dx ? 0x02 : (down < dx ? 0x04 : 0x00);
}

}  // namespace

PathCell ControlBlocks::point(unsigned at) const {
    // Keep bit 16: absolute,X crosses the bank boundary (follow_trail without a block).
    const auto byte = [this](unsigned a) { return m_[(kControlLink + a) & 0x1FFFF]; };
    return {byte(at), byte(at + 1), byte(at + 2)};
}

PathWalker ControlBlocks::walker(std::uint16_t holder) const {
    const MoverKind kind = holder < kBoy ? MoverKind::Monster : (holder == kDog ? MoverKind::Dog : MoverKind::Boy);
    return {path_->grid, path_->movement, path_->path, kind};
}

void ControlBlocks::set_low(FigureRef& f, ActorWord word, std::uint8_t v) {
    f.set(word, u16((f.get(word) & 0xFF00) | v));  // STA in 8 bits
}

void ControlBlocks::halt(FigureRef& f) {
    // $8F9C28
    f.set(ActorWord::MaxStep, 0);
    f.set(ActorWord::State, u16(f.get(ActorWord::State) & ~kStateSteered));
}

void ControlBlocks::follow_trail(FigureRef& f, std::uint16_t x) {
    use(x);
    // Like absolute,X in the original, do not mask the address. With x = $FFFF (no block, only via DP $4E,
    // $8FDAAD), the fields land in the map sets in bank $7F.
    const auto field = [this, x](std::size_t at) { return peek_u16(m_, at + x); };
    const std::uint16_t flags = field(kFollowFlags);
    if (flags & kFlagDirect) {  // $8F9D57
        face_point(f, field(kTargetX), field(kTargetY));
        if (f.get(ActorWord::MaxStep) == 0) stop_motion(f);
        return;
    }
    if (!(flags & kFlagFound)) {
        f.set(ActorWord::State, u16(f.get(ActorWord::State) & ~kStateSteered));
        return head_open(f, field(kTargetX), field(kTargetY));
    }
    if (u16(x + kPoint) >= field(kFollowRead)) return halt(f);
    head_along(f, x);
}

void ControlBlocks::head_along(FigureRef& f, std::uint16_t x) {
    // $8F9BFF: aim at the second point of the trail, one cell step ahead of the first ($8F9E74).
    if (!path_) return note("Spur ohne Karte ($8F9BE4)");
    const std::uint16_t cell = f.get(ActorWord::CellPos);
    const PathCell next = point(x + kPoint);
    const Heading to_next =
        heading(static_cast<std::uint8_t>(next.x - cell), static_cast<std::uint8_t>(next.y - (cell >> 8)));
    if (to_next.count == 0) return halt(f);
    f.set(ActorWord::Flags, u16(f.get(ActorWord::Flags) | kFlagsOnPath));
    PathCell at = point(x);
    const Heading along = heading(static_cast<std::uint8_t>(next.x - at.x), static_cast<std::uint8_t>(next.y - at.y));
    int kind = 0;
    int aim_x = next.x * 16 + 8, aim_y = next.y * 16 + 8;  // When blocked, aim at the center of the second point
    if (walker(f.address()).one(at, along.direction & 0x0E, &kind)) {
        aim_x = at.x * 16 + path_->path.aim_x[static_cast<std::size_t>(kind)];
        aim_y = at.y * 16 + path_->path.aim_y[static_cast<std::size_t>(kind)];
    }
    const auto dx = static_cast<std::uint8_t>(aim_x - f.get(ActorWord::X));
    const auto dy = static_cast<std::uint8_t>(aim_y - f.get(ActorWord::Y));
    std::uint8_t facing = 0, step = 0;
    if (!(along.direction & 2)) {  // Straight segment
        const Heading h = heading(dx, dy);
        facing = h.direction;
        step = (facing & 2) ? short_side(dx, dy) : h.count;
    } else {
        facing = slant_aim(dx, dy);
        step = (facing & 2) ? static_cast<std::uint8_t>((dx & 0x80) ? 0x100 - dx : dx) : side_difference(dx, dy);
    }
    set_low(f, ActorWord::Facing, facing);
    set_low(f, ActorWord::MaxStep, step);
}

void ControlBlocks::head_open(FigureRef& f, std::uint16_t tx, std::uint16_t ty) {
    // The random bit comes from $0E96 and the spread from $8FAB1F.
    const bool free_turn = (f.get(ActorWord::Speed) & kSpeedAlwaysTurn) != 0;
    if (!(f.word(kAnimWait) & 0x1F)) {
        bool bit = (r16(kTurnBits) & 1) != 0;
        const std::uint16_t rest = u16(r16(kTurnBits) >> 1);
        w16(kTurnBits, rest);
        if (rest == 0) {
            bool carry = bit;  // Shifted out of $0E96: 1 unless the word was never set
            const std::uint16_t random = script::random_step(m_, carry);
            w16(kTurnBits, u16(0x8000 | random >> 1));
            bit = (random & 1) != 0;
        }
        if (bit) {
            bool carry = true;
            const std::uint16_t i = script::random_step(m_, carry) & 0x3E;
            const std::uint16_t to = octant(u16(tx - f.get(ActorWord::X)), u16(ty - f.get(ActorWord::Y)));
            const std::uint16_t turn = path_ ? path_->path.jitter[i / 2u] : std::uint16_t{0};
            const std::uint16_t facing = u16((to + turn) & 0x0E);
            if (free_turn || ((facing - f.get(ActorWord::Facing) + 1) & 0x0E) >= 3) f.set(ActorWord::Facing, facing);
            return;
        }
    }
    if (!free_turn || (r16(kOldFlags) & 1)) f.set(ActorWord::MaxStep, 0);
}

void ControlBlocks::aim_at(const FigureRef& target, std::uint16_t x) {
    w16(kTargetX + x, target.get(ActorWord::X));
    w16(kTargetY + x, target.get(ActorWord::Y));
    // $3BFA gets the word at +$17 (level in the high byte), then the cell is written over it at $3BF9.
    w16(kFollowAt + 1u + x, target.word(w(ActorWord::Level) - 1u));
    w16(kFollowAt + x, target.get(ActorWord::CellPos));
    w16(kMotionStep + x, 0);
    follow_check(x);
}

ControlBlocks::TrailLength ControlBlocks::trail_length(std::uint16_t x, std::uint8_t limit) const {
    if (!(r16(kFollowFlags + x) & kFlagFound)) return {true, 0};
    const auto byte = [this](unsigned a) { return m_[u16(kControlLink + a)]; };
    // Walk segments backward from the end. The original computes lengths as negative values.
    const auto down = [](std::uint8_t v) { return static_cast<std::uint8_t>((v & 0x80) ? v : 0x100 - v); };
    std::uint8_t left = limit;
    for (int at = r16(kFollowRead + x) - 5; at >= x; at -= 3) {
        const auto vertical = static_cast<std::uint8_t>(down(static_cast<std::uint8_t>(byte(at) - byte(at + 3))) << 1);
        const auto horizontal = down(static_cast<std::uint8_t>(byte(at - 1) - byte(at + 2)));
        const std::uint8_t cost = ((horizontal - vertical) & 0x80) ? horizontal : vertical;
        const auto rest = static_cast<std::uint8_t>(cost + left);
        if (rest & 0x80) return {false, limit};
        left = rest;
    }
    return {true, static_cast<std::uint8_t>(limit - left)};
}

}  // namespace evermore

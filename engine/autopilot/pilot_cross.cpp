// The way over quicksand (map 89). The strip around a hole opens it, the current pulls for about 180 passes, then the
// hole closes; the sand itself swallows whoever stays on it for 25 passes (docs/slice/kaefernest.md).
#include <algorithm>
#include <cstdlib>
#include <vector>

#include "autopilot/pilot.h"
#include "autopilot/pilot_shared.h"
#include "core/bytes.h"
#include "script/memory.h"
#include "sprite/actor_word.h"

namespace evermore::autopilot {
namespace {

constexpr int kSandSettles = 280;  // quicksand: frames from the first step on its edge until the hole is shut again
constexpr int kClearWait = 1200;   // at most so much longer for an enemy that stands in the way over the sand

}  // namespace

// phase_ 0: to the edge, 1: wait there and hit whoever comes, 2: straight across.
Buttons Pilot::cross(const game::Flow& flow) {
    const ScriptMap* map = map_of(flow.scene());
    if (!map) {
        failure_ = "crossing without a map and a player figure";
        return std::nullopt;
    }
    if (!in_control(*map)) return kIdle;
    const std::uint16_t player = peek_u16(map->script().mem, script::kPlayer);
    const Point me{word_of(*map, player, ActorWord::X), word_of(*map, player, ActorWord::Y)};
    const Point to = phase_ == 2 ? Point{goal_.x, goal_.y} : goal_.edge;
    const int dx = to.x - me.x, dy = to.y - me.y;
    const bool there = std::abs(dx) <= kReach && std::abs(dy) <= kReach;
    if (there && phase_ == 2) return std::nullopt;
    if (there && phase_ == 0) phase_ = 1, steady_ = 0;
    if (phase_ == 1) return wait_at_edge(*map, player, {dx, dy});
    // Pushed off the line or back over the edge: all over again.
    if (phase_ == 2 && off_line(me)) phase_ = 0;
    if (phase_ == 0) return follow(*map, player, to).value_or(kIdle);
    if (std::abs(dx) > std::abs(dy)) return move(*map, dx > 0 ? Pad::Right : Pad::Left);
    return move(*map, dy > 0 ? Pad::Down : Pad::Up);
}

Buttons Pilot::wait_at_edge(const ScriptMap& map, std::uint16_t player, Point d) {
    ++steady_;
    // Knocked away from the edge: back and wait again.
    if (std::abs(d.x) > 2 * kReach || std::abs(d.y) > 2 * kReach)
        phase_ = 0;
    else if (steady_ >= kSandSettles + kClearWait || (steady_ >= kSandSettles && !way_blocked(map)))
        phase_ = 2;
    return hit_in_reach(map, player);
}

bool Pilot::off_line(Point me) const {
    const int x0 = std::min(goal_.edge.x, goal_.x), x1 = std::max(goal_.edge.x, goal_.x);
    const int y0 = std::min(goal_.edge.y, goal_.y), y1 = std::max(goal_.edge.y, goal_.y);
    constexpr int kAside = 3 * kReach;
    return me.x < x0 - kAside || me.x > x1 + kAside || me.y < y0 - kAside || me.y > y1 + kAside;
}

// An enemy on the way or right behind it would push the boy back into the sand.
bool Pilot::way_blocked(const ScriptMap& map) const {
    const int x0 = std::min(goal_.edge.x, goal_.x), x1 = std::max(goal_.edge.x, goal_.x);
    const int y0 = std::min(goal_.edge.y, goal_.y), y1 = std::max(goal_.edge.y, goal_.y);
    const std::vector<std::uint16_t> enemies = standing_enemies(data_, map);
    return std::any_of(enemies.begin(), enemies.end(), [&](std::uint16_t figure) {
        const int x = word_of(map, figure, ActorWord::X), y = word_of(map, figure, ActorWord::Y);
        return x > x0 - kNear && x < x1 + kNear && y > y0 - kNear && y < y1 + kNear;
    });
}

std::uint16_t Pilot::hit_in_reach(const ScriptMap& map, std::uint16_t player) {
    ++since_shot_;
    if (word_of(map, player, ActorWord::Charge) < kChargeFull && since_shot_ >= kShootFrames) return kIdle;
    for (const std::uint16_t figure : standing_enemies(data_, map)) {
        const int dx = word_of(map, figure, ActorWord::X) - word_of(map, player, ActorWord::X);
        const int dy = word_of(map, figure, ActorWord::Y) - word_of(map, player, ActorWord::Y);
        if (std::abs(dx) > kReachX || std::abs(dy) > kReachY) continue;
        const Pad face = std::abs(dy) > std::abs(dx) ? (dy > 0 ? Pad::Down : Pad::Up) : dx > 0 ? Pad::Right : Pad::Left;
        if (since_shot_ >= kShootEvery) since_shot_ = 0;
        return since_shot_ < kShootFrames ? static_cast<std::uint16_t>(bits(face) | bits(Pad::B)) : kIdle;
    }
    return kIdle;
}

}  // namespace evermore::autopilot

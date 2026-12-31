// fight from: a boss that stands and is hit from one place (Thraxx, map 24, docs/slice/thraxx.md).
#include <cstdlib>

#include "autopilot/pilot.h"
#include "autopilot/pilot_shared.h"
#include "sprite/actor_word.h"

namespace evermore::autopilot {
namespace {

constexpr int kBlowRest = 20;  // frames between two blows, the weapon need not be full to count
constexpr int kBarred = 64;    // so far back from the place something can bar the way into it

}  // namespace

std::uint16_t Pilot::fight_from(const ScriptMap& map, std::uint16_t player) {
    if (const Buttons held = tapping()) return *held;
    if (!obeys(map)) return kIdle;
    const auto strike = [this](Pad direction) {
        tap(static_cast<std::uint16_t>(bits(direction) | bits(Pad::B)), kBlowRest);
        return tapping().value_or(kIdle);
    };
    const Point spot = open_spot(map, player);
    const int dx = spot.x - word_of(map, player, ActorWord::X), dy = spot.y - word_of(map, player, ActorWord::Y);
    if (std::abs(dx) <= kReach && std::abs(dy) <= kReach) return strike(goal_.button);
    if (const Buttons held = follow(map, player, spot)) return *held;
    // No way: the ribs have closed around him. B at them from inside opens them again.
    for (const Pad side : {Pad::Left, Pad::Right, Pad::Up, Pad::Down})
        if (object_ahead(map, player, side)) return strike(side);
    return kIdle;
}

Point Pilot::open_spot(const ScriptMap& map, std::uint16_t player) {
    const int back_x = goal_.button == Pad::Left ? 1 : goal_.button == Pad::Right ? -1 : 0;
    const int back_y = goal_.button == Pad::Up ? 1 : goal_.button == Pad::Down ? -1 : 0;
    Point spot{goal_.x, goal_.y};
    for (int back = 0; back <= kBarred; ++back) {
        const Point at{goal_.x + back * back_x, goal_.y + back * back_y};
        if (!free_at(map, player, at)) spot = {at.x + back_x, at.y + back_y};
    }
    return spot;
}

}  // namespace evermore::autopilot

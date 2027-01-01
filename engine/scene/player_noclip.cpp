#include "scene/player.h"

#include <algorithm>
#include <cstdlib>
#include <limits>

#include "scene/actors.h"
#include "scene/figure_ram.h"
#include "scene/steering.h"
#include "script/memory.h"

namespace evermore {
namespace {

constexpr int kCellPixels = 16;
constexpr int kGridPixels = 0x1000;
constexpr int kDogLeash = 4 * kCellPixels;
constexpr std::uint16_t kDogUnavailable = 0x1061;  // skip, script control, stand or frozen (+$10)

template <typename Place>
bool search_open_ground(MoveBounds bounds, const FieldActors::Spot& spot, int spacing, const Place& try_place) {
    if (bounds.x_min >= bounds.x_max || bounds.y_min >= bounds.y_max) return false;
    const int origin_x = std::clamp<int>(spot.x, bounds.x_min, bounds.x_max - 1);
    const int origin_y = std::clamp<int>(spot.y, bounds.y_min, bounds.y_max - 1);
    int best = std::numeric_limits<int>::max();
    for (int row = bounds.y_min / spacing; row <= (bounds.y_max - 1) / spacing; ++row) {
        const int py = std::clamp(row * spacing + spacing / 2, bounds.y_min, bounds.y_max - 1);
        for (int col = bounds.x_min / spacing; col <= (bounds.x_max - 1) / spacing; ++col) {
            const int px = std::clamp(col * spacing + spacing / 2, bounds.x_min, bounds.x_max - 1);
            const int dx = px - origin_x, dy = py - origin_y;
            const int distance = dx * dx + dy * dy;
            if (distance < best && try_place(px, py)) best = distance;
        }
    }
    return best != std::numeric_limits<int>::max();
}

}  // namespace

bool FieldActors::place_on_open_ground(const Spot& spot, LandingSearch search) {
    if (!figure_ram::in_chain(wram_, spot.figure)) return false;
    current_ = spot.figure;
    const ActorBlock before = load(current_);
    Mover m = mover(before);
    const MoveContext ctx = move_context(before, PositionCheck::Landing);
    const auto place_if_free = [&](int x, int y) {
        if (!ctx.grid.contains(x, y)) return false;
        const auto attr = ctx.grid.attribute_at(x, y);
        const auto level =
            x == before.get(ActorWord::X) && y == before.get(ActorWord::Y) && (attr & (kAttrRamp | kAttrLevelFree))
                ? before.get(ActorWord::Level)
                : cell_level(attr);
        if (!shape_free(x, y, level, m.kind, ctx) || (ctx.actor_free && !ctx.actor_free(x, y, level))) return false;
        place(m, x, y, level, ctx.grid);
        return true;
    };
    if (!place_if_free(spot.x, spot.y)) {
        const MoveBounds bounds{std::max(ctx.bounds.x_min, 0), std::max(ctx.bounds.y_min, 0),
                                std::min({ctx.bounds.x_max, ctx.grid.width * kCellPixels, kGridPixels}),
                                std::min({ctx.bounds.y_max, ctx.grid.height * kCellPixels, kGridPixels})};
        if (!search_open_ground(bounds, spot, kCellPixels, place_if_free) &&
            (search == LandingSearch::Cells || !search_open_ground(bounds, spot, 1, place_if_free)))
            return false;
    }
    ActorBlock after = before;
    apply_position(after, m);
    store(current_, before, after);
    if (m.x != before.get(ActorWord::X) || m.y != before.get(ActorWord::Y)) {
        const auto trail = after.get(ActorWord::Attached3);
        if (trail < actors::kControlBlocksEnd) {
            FigureRef figure(wram_, current_);
            ControlBlocks(wram_).reset_follow(figure, trail);
        }
    }
    return true;
}

bool FieldActors::place_on_open_ground(evermore::span<std::uint8_t> wram, const CollisionGrid& grid, const Spot& spot) {
    if (!attach(wram, grid)) return false;
    const bool placed = place_on_open_ground(spot);
    grid_ = nullptr;
    wram_ = {};
    return placed;
}

void FieldActors::resolve_walls(evermore::span<std::uint8_t> wram, const CollisionGrid& grid) {
    if (!attach(wram, grid)) return;
    for (const auto figure : {script::kBoyEntity, script::kDogEntity}) {
        const ActorBlock b = load(figure);
        place_on_open_ground({figure, b.get(ActorWord::X), b.get(ActorWord::Y)});
    }
    grid_ = nullptr;
    wram_ = {};
}

void FieldActors::catch_up_dog() {
    if (r16(script::kPlayer) != script::kBoyEntity || !figure_ram::in_chain(wram_, script::kBoyEntity) ||
        !figure_ram::in_chain(wram_, script::kDogEntity))
        return;
    const ActorBlock boy = load(script::kBoyEntity), dog = load(script::kDogEntity);
    if ((dog.get(ActorWord::State) & kDogUnavailable) || !(dog.get(ActorWord::Attached2) & 0x8000) ||
        dog.get(ActorWord::Hp) == 0)
        return;
    const int x = boy.get(ActorWord::X), y = boy.get(ActorWord::Y);
    if (std::abs(x - dog.get(ActorWord::X)) <= kDogLeash && std::abs(y - dog.get(ActorWord::Y)) <= kDogLeash) return;
    const int side = dog.get(ActorWord::X) < x ? -kCellPixels : kCellPixels;
    place_on_open_ground({script::kDogEntity, wrap16(std::max(0, x + side)), wrap16(y)}, LandingSearch::Cells);
}

}  // namespace evermore

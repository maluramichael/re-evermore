// The doors of Ivor Tower, town (maps 123 to 125) and hall (map 111): after each one the boy stands on free floor
// beside the door, no script has stopped, and the way back leads to the map he came from. Arrival = the place in
// CHANGE_MAP plus the 48 pixels the enter script walks him in ($93A050).
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>

#include "check.h"
#include "core/bytes.h"
#include "core/format.h"
#include "game/teleport.h"
#include "game_support.h"
#include "menu/ring_lists.h"
#include "scene/pad.h"
#include "scene/script_map.h"
#include "script/memory.h"

using namespace evermore;
using namespace evermore::game;
using evermore::game::Spot;  // not the one of the scene
using evermore::test::check;

namespace {

constexpr int kHall = 111, kArcade = 112, kSquare = 110, kLowerTown = 123, kUpperTown = 124, kHouses = 125;

struct Door {
    int from = 0;
    Spot step;  // middle of the step trigger
    int to = 0;
    Spot arrival;
    Pad back = Pad::Up;
};

constexpr Door kAmuletDoor{kUpperTown, {1360, 256}, kHouses, {1120, 176}, Pad::Up};
constexpr Door kHallRight{kHall, {464, 264}, kArcade, {56, 328}, Pad::Left};

constexpr Door kOtherDoors[] = {
    {kHall, {240, 448}, kSquare, {496, 600}, Pad::Up},
    {kSquare, {360, 944}, kUpperTown, {512, 136}, Pad::Up},
    {kUpperTown, {352, 824}, kHouses, {128, 520}, Pad::Down},
    {kUpperTown, {544, 824}, kHouses, {448, 520}, Pad::Down},
    {kUpperTown, {928, 824}, kHouses, {912, 920}, Pad::Down},
    {kUpperTown, {1296, 824}, kHouses, {912, 920}, Pad::Down},
    {kUpperTown, {1136, 360}, kHouses, {896, 520}, Pad::Down},
    {kUpperTown, {1320, 600}, kHouses, {640, 144}, Pad::Up},
    {kUpperTown, {256, 944}, kLowerTown, {256, 56}, Pad::Up},
    {kLowerTown, {1200, 616}, kHouses, {1616, 616}, Pad::Down},
    {kLowerTown, {1280, 200}, kHouses, {1616, 616}, Pad::Down},
    {kLowerTown, {880, 200}, kHouses, {1616, 616}, Pad::Down},
    {kLowerTown, {480, 200}, kHouses, {1616, 616}, Pad::Down},
    {kLowerTown, {224, 752}, 118, {352, 120}, Pad::Up},
    {kLowerTown, {16, 496}, 78, {408, 1560}, Pad::Right},
};

Spot place(const FieldStage& s, std::uint16_t holder) {
    const std::size_t figure = peek_u16(s.wram(), holder);
    return {peek_u16(s.wram(), figure + script::kEntityX), peek_u16(s.wram(), figure + script::kEntityY)};
}

bool close_to(Spot a, Spot b, int distance) {
    return std::abs(a.x - b.x) <= distance && std::abs(a.y - b.y) <= distance;
}

void hold(FieldStage& s, int frames, Pad key) {
    for (int i = 0; i < frames; ++i) s.step(static_cast<std::uint16_t>(key));
}

void wait(FieldStage& s, int frames) {
    for (int i = 0; i < frames; ++i) s.step(0);
}

void put_boy(FieldStage& s, Spot at) {
    s.set_pass_seam([at, placed = false](script::Vm& vm) mutable {
        if (placed) return;
        placed = true;
        const auto boy = vm.r16(script::kBoy);
        vm.w16(script::u16(boy + script::kEntityX), at.x);
        vm.w16(script::u16(boy + script::kEntityY), at.y);
    });
}

// Puts the boy on the step trigger, where a small move sets it off, and waits for the walk in on the other side.
void go_through(FieldStage& s, const Door& door) {
    constexpr int kSteps = 300, kWalkIn = 200;
    put_boy(s, door.step);
    s.step(0);
    for (int i = 0; i < kSteps && s.info().map == door.from; ++i)
        s.step(static_cast<std::uint16_t>(i / 4 % 2 ? Pad::Left : Pad::Right));
    wait(s, kWalkIn);
}

std::unique_ptr<FieldStage> on_map(const GameData& data, const FieldStage& base, int map) {
    const Room* room = data.room(map);
    auto stage = room ? teleport_stage(data, base, *room, Kit::Everything) : nullptr;
    if (!stage) return nullptr;
    stage->set_god_mode(true);
    wait(*stage, 200);
    return stage;
}

// The stage behind the door, nullptr if the boy did not arrive.
std::unique_ptr<FieldStage> behind(const GameData& data, const FieldStage& base, const Door& door) {
    auto stage = on_map(data, base, door.from);
    if (!stage || stage->info().map != door.from) {
        check(false, format("map {} holds the party after a jump", door.from));
        return nullptr;
    }
    go_through(*stage, door);
    const Spot boy = place(*stage, script::kBoy), dog = place(*stage, script::kDog);
    const std::string name = format("door {},{} of map {}", door.step.x, door.step.y, door.from);
    const bool arrived = stage->info().map == door.to && close_to(boy, door.arrival, 1);
    check(arrived, format("{}: boy on map {} at {},{}", name, stage->info().map, boy.x, boy.y));
    check(close_to(dog, boy, 64), format("{}: dog beside him at {},{}", name, dog.x, dog.y));
    check(stage->report().halt.empty(), name + ": no script stopped " + stage->report().halt);
    return arrived ? std::move(stage) : nullptr;
}

void check_way_back(FieldStage& s, const Door& door) {
    constexpr int kWay = 200;
    for (int i = 0; i < kWay && s.info().map == door.to; ++i) s.step(static_cast<std::uint16_t>(door.back));
    wait(s, kWay);
    check(s.info().map == door.from, format("back from map {} to map {}, now {}", door.to, door.from, s.info().map));
    const Spot boy = place(s, script::kBoy);
    hold(s, 12, Pad::Left);
    const Spot left = place(s, script::kBoy);
    hold(s, 12, Pad::Right);
    const Spot right = place(s, script::kBoy);
    check(left.x != boy.x || right.x != left.x, format("the boy can move again on map {}", door.from));
}

}  // namespace

// The start script of map 125 creates more figures here than there are free palette rows ($90CDF9).
EVERMORE_TEST_DATA(field_play_ivory_amulet_door_lands_on_floor) {
    constexpr Spot kBelowChest{1184, 168};
    const auto data = evermore::test::game_data(rom_dir);
    const auto base = data ? new_game_stage(*data) : nullptr;
    if (!base) return check(false, "a new game starts");
    const auto stage = behind(*data, *base, kAmuletDoor);
    if (!stage) return;
    // The script of the right chest ($99D19A) counts up the first word.
    const int before = stage->wram()[menu::kPouchWords];
    hold(*stage, 60, Pad::Right);
    for (int i = 0; i < 60 && place(*stage, script::kBoy).x > kBelowChest.x; ++i) hold(*stage, 1, Pad::Left);
    hold(*stage, 30, Pad::Up);
    const Spot boy = place(*stage, script::kBoy);
    hold(*stage, 4, Pad::B);
    wait(*stage, 120);
    check(stage->wram()[menu::kPouchWords] == before + 1, format("the chest opens from {},{}", boy.x, boy.y));

    const auto again = behind(*data, *base, kAmuletDoor);
    if (again) check_way_back(*again, kAmuletDoor);
}

EVERMORE_TEST_DATA(field_play_map111_right_exit_lands_on_floor) {
    const auto data = evermore::test::game_data(rom_dir);
    const auto base = data ? new_game_stage(*data) : nullptr;
    if (!base) return check(false, "a new game starts");
    const auto hall = on_map(*data, *base, kHall);
    const Spot boy = hall ? place(*hall, script::kBoy) : Spot{};
    check(hall && hall->info().map == kHall && close_to(boy, {240, 408}, 1),
          format("a jump into the hall stays there: {},{}", boy.x, boy.y));
    if (const auto stage = behind(*data, *base, kHallRight)) check_way_back(*stage, kHallRight);
}

EVERMORE_TEST_DATA(field_play_ivory_doors_lead_back) {
    const auto data = evermore::test::game_data(rom_dir);
    const auto base = data ? new_game_stage(*data) : nullptr;
    if (!base) return check(false, "a new game starts");
    for (const Door& door : kOtherDoors)
        if (const auto stage = behind(*data, *base, door)) check_way_back(*stage, door);
}

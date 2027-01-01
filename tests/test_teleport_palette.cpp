#include <algorithm>

#include "check.h"
#include "core/format.h"
#include "game/teleport.h"
#include "game_support.h"
#include "scene/party.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;

namespace {

bool same_row(const FieldStage& a, const FieldStage& b, int row) {
    const int first = ObjPaletteSnes::row_first_color(row);
    return std::equal(a.ppu().cgram.begin() + first, a.ppu().cgram.begin() + first + 15, b.ppu().cgram.begin() + first);
}

}  // namespace

EVERMORE_TEST_DATA(game_teleport_resets_party_palettes) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    const auto base = new_game_stage(*data);
    constexpr int kSourceMap = 38;
    const auto* source = data->room(kSourceMap);
    if (!base || !source) return check(false, "source map and new game loaded");
    const auto clean = teleport_stage(*data, *base, *source, Kit::Carried);
    auto tinted = teleport_stage(*data, *base, *source, Kit::Carried);
    if (!clean || !tinted) return check(false, "both source scenes started");
    for (int frame = 0; frame < 40; ++frame) {
        clean->step(0);
        tinted->step(0);
    }
    check(clean->info().map == kSourceMap, "clean source reached map 38");
    check(tinted->info().map == kSourceMap, "recolored source reached map 38");

    // Set the same override words a source map can leave behind, then let the equipment pass apply them.
    tinted->set_pass_seam([](script::Vm& vm) {
        vm.w16(0x23CD, 0x20);
        vm.w16(0x23CF, 0x40);
        request_gear_again(vm);
    });
    for (int frame = 0; frame < 20; ++frame) {
        clean->step(0);
        tinted->step(0);
    }
    constexpr int kBoyRow = 6, kDogRow = 7;
    check(!same_row(*clean, *tinted, kBoyRow), "source boy palette was recolored");
    check(!same_row(*clean, *tinted, kDogRow), "source dog palette was recolored");

    for (int map = 0; map < kRoomCount; ++map) {
        const auto* room = data->room(map);
        if (!room) return check(false, "destination map loaded");
        auto normal = teleport_stage(*data, *clean, *room, Kit::Carried);
        auto jump = teleport_stage(*data, *tinted, *room, Kit::Carried);
        if (!normal || !jump) return check(false, "both teleports started");
        bool reached = false;
        // Some enter scripts change maps again within these frames.
        for (int frame = 0; frame < 20; ++frame) {
            normal->step(0);
            jump->step(0);
            reached |= jump->info().map == map && normal->info().map == map;
        }
        check(reached && jump->info().map == normal->info().map, format("both paths reached map {}", map));
        check(same_row(*normal, *jump, kBoyRow), format("map {}: boy has the normal colors", map));
        check(same_row(*normal, *jump, kDogRow), format("map {}: dog has the normal colors", map));
    }
}

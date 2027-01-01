#include <algorithm>

#include "check.h"
#include "core/format.h"
#include "game/teleport.h"
#include "game_support.h"
#include "gfx/ppu_dump.h"
#include "scene/party.h"
#include "support.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;

namespace {

bool same_row(const FieldStage& a, const FieldStage& b, int row) {
    const int first = ObjPaletteSnes::row_first_color(row);
    return std::equal(a.ppu().cgram.begin() + first, a.ppu().cgram.begin() + first + 15, b.ppu().cgram.begin() + first);
}

// From the desert map 48 into Crustacia (map 104) by a step exit: CHANGE_MAP runs, no teleporter reset.
std::unique_ptr<FieldStage> walk_into_town(const GameData& data, const FieldStage& base) {
    const auto* desert = data.room(48);
    auto walker = desert ? teleport_stage(data, base, *desert, Kit::Carried) : nullptr;
    if (!walker) return nullptr;
    for (int frame = 0; frame < 200; ++frame) walker->step(0);
    // The exit at cells (42,21)-(45,22) of the trigger list (script $96C274).
    const auto x = static_cast<std::uint16_t>((43 - desert->header[0]) * 16 + 8);
    const auto y = static_cast<std::uint16_t>((21 - desert->header[1]) * 16 + 8);
    walker->set_pass_seam([x, y, placed = false](script::Vm& vm) mutable {
        if (placed) return;
        placed = true;
        const auto boy = vm.r16(script::kBoy);
        vm.w16(script::u16(boy + script::kEntityX), x);
        vm.w16(script::u16(boy + script::kEntityY), y);
    });
    constexpr Pad kKeys[] = {Pad::Left, Pad::Right, Pad::Up, Pad::Down};
    for (int frame = 0; frame < 1200 && walker->info().map == desert->index; ++frame)
        walker->step(frame < 200 ? std::uint16_t{0} : static_cast<std::uint16_t>(kKeys[(frame / 8) % 4]));
    return walker;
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

EVERMORE_TEST_DATA(game_teleport_pirate_town_party_colors) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "Europe ROM loaded");
    // A recorded state of the original: the dog has joined the boy by then, unlike in a new game.
    const auto dir = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle") / "121-dschungel-kontrolle";
    std::vector<std::uint8_t> dumped;
    PpuState picture;
    bool static_frame = false;
    std::string error;
    if (!evermore::test::read_file(dir / "wram.bin", dumped) ||
        !load_oracle_checkpoint(dir.wstring(), picture, static_frame, error))
        return evermore::test::skip("checkpoint 121 is missing in " + dir.string());
    const auto base = std::make_unique<FieldStage>(*data, *data->room(dumped[script::kMap]), 1, dumped, picture);
    constexpr int kTown = 104, kBoyRow = 6, kDogRow = 7;
    const auto* town = data->room(kTown);
    const auto walker = base ? walk_into_town(*data, *base) : nullptr;
    if (!town || !walker || walker->info().map != kTown) return check(false, "walked from map 48 into map 104");
    for (int frame = 0; frame < 300; ++frame) walker->step(0);

    for (const int from : {49, 38, 4, 13, 70}) {
        const auto* room = data->room(from);
        const auto there = room ? teleport_stage(*data, *base, *room, Kit::Carried) : nullptr;
        if (!there) return check(false, "source scene started");
        for (int frame = 0; frame < 200; ++frame) there->step(0);
        const auto jump = teleport_stage(*data, *there, *town, Kit::Carried);
        if (!jump) return check(false, "teleport to map 104 started");
        for (int frame = 0; frame < 300; ++frame) jump->step(0);
        check(jump->info().map == kTown, format("teleport from map {} reached map 104", from));
        check(same_row(*walker, *jump, kBoyRow), format("from map {}: boy as after a normal entry", from));
        check(same_row(*walker, *jump, kDogRow), format("from map {}: dog as after a normal entry", from));
    }
}

// Color cycles a script starts on a palette row (engine/scene/color_cycles.h). The operands of the command are in
// tests/test_script.cpp.
#include <array>
#include <cstdint>
#include <string>

#include "check.h"
#include "core/format.h"
#include "rom/rom_check.h"
#include "scene/actors.h"
#include "scene/color_cycles.h"
#include "scene/effect_script.h"
#include "script/memory.h"
#include "script/vm.h"
#include "support.h"
#include "world/room.h"

using namespace evermore;
using evermore::script::ScriptHost;
using evermore::script::Vm;
using evermore::test::check;
using evermore::test::skip;

// What $B6 does, against the original's routine: tools/oracle/rom_run.py <rom> cycles.
EVERMORE_TEST_DATA(color_cycles_like_original) {
    const auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("no ROM");
    Vm vm(rom);
    ActorEngine engine(rom);
    const Room room;
    Field field(room);
    const auto start = [&](ScriptHost::ColorCycle c) { start_color_cycle(vm, engine, field, c); };
    const auto place = [&](std::size_t i) {
        const Field::CycleSlot s = i < kSpriteCycles ? field.cycles[i] : load_sprite_cycles(vm)[i];
        return evermore::format("{} {} {} {} {}", s.first, s.a, s.b, int{s.speed}, s.counter);
    };

    vm.w16(kRowPalette, 0x20);
    start({10, 1, 15, 0});
    check(place(20) == "161 0 15 0 0", "row 10, speed 0: nothing turns: " + place(20));
    check(vm.r16(actors::kPalCache + 2 * 2) == 0xA7F0, "sprite row 2 has the palette of $23CB");
    constexpr std::array<std::uint16_t, 14> kColors = {0x7FDC, 0x7FE8, 0x7F00, 0x75C0, 0x74A0, 0x7FE8, 0x7F00,
                                                       0x7DE0, 0x7CC0, 0x7D41, 0x7DC2, 0x7E44, 0x7EC5, 0x7F46};
    bool same = true;
    for (std::size_t i = 0; i < kColors.size(); ++i)
        same = same && vm.r16(script::kPaletteBuffer + 2 * (161 + static_cast<std::uint32_t>(i))) == kColors[i];
    check(same, "its colors are in the palette buffer");
    check(engine.take_uploads().size() == 1, "and go to the screen");

    start({14, 1, 14, 5});
    check(place(28) == "225 0 14 5 5", "row 14 forward: " + place(28));
    for (int i = 0; i < 5; ++i) tick_effect_colors(vm, engine, field);
    check(place(28) == "225 1 13 5 5", "one step after five passes: " + place(28));

    vm.w16(kRowPalette, 0);
    engine.take_uploads();
    start({14, 1, 14, -5});
    check(place(28) == "225 14 0 -5 5", "row 14 backward: " + place(28));
    check(engine.take_uploads().empty(), "without $23CB the row keeps its palette");

    start({3, 1, 4, 5});
    start({3, 8, 3, 6});
    start({3, 12, 3, 7});
    check(place(6) == "49 0 4 5 5" && place(7) == "56 0 3 6 6" && place(5) == "60 0 3 7 7",
          "background row 3, the second and third cycle beside it: " + place(6) + ", " + place(7) + ", " + place(5));
    check(vm.error.empty(), "no error: " + vm.error);
    start({16, 1, 4, 5});
    check(!vm.error.empty(), "a row that does not exist stops the script");
}

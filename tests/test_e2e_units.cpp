// Parts of the flow test (tests/test_e2e.cpp) that can be checked without game data: the handover between the scenes,
// the figure chain and the map's clock.
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "check.h"
#include "game/field_stage.h"
#include "game/scene_carry.h"
#include "sprite/actor.h"
#include "support.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;

// Handover without game data (game/scene_carry.h): the name lands in the buffer of boy or dog with 0 behind it, the
// rest stays; without a handover there is none. Bank $7F and streaming buffer go on separately and can be written
// into a WRAM image and read back without loss (FieldStage::after_script).
EVERMORE_TEST(e2e_scene_carry) {
    auto in = std::make_shared<SceneCarry>();
    in->memory.assign(0x20000, 0xAA);
    const std::vector<std::uint8_t> boy = {'B', 'o', 'y'};
    const auto named = carry_with_name(in, false, boy);
    const auto& m = named->memory;
    check(m[0x2210] == 'B' && m[0x2211] == 'o' && m[0x2212] == 'y' && m[0x2213] == 0 && m[0x2214] == 0xAA &&
              m[0x220F] == 0xAA && m[0x2234] == 0xAA,
          "name of the boy from $2210 with 0 behind, neighbours unchanged");
    const std::vector<std::uint8_t> long_name(40, 'x');
    const auto dog = carry_with_name(in, true, long_name);
    check(dog->memory[0x2234] == 'x' && dog->memory[0x2234 + 0x23] == 0 && dog->memory[0x2234 + 0x24] == 0xAA,
          "too long dog name from $2234 cut to the buffer");
    check(in->memory[0x2210] == 0xAA, "the handover before stays unchanged");
    check(carry_with_name(nullptr, false, boy) == nullptr, "none without a handover");
    FieldCarry field;
    field.bank7f.assign(0x10000, 0x5C);
    field.row_buffer[1][3] = 0x1234;
    field.col_buffer[0][31] = 0xBEEF;
    std::vector<std::uint8_t> w(0x20000, 0xAA);
    carry_to_wram(field, w);
    check(w[0x10000] == 0x5C && w[0x1FFFF] == 0x5C && w[0x09BA + 6] == 0x34 && w[0x09BA + 7] == 0x12 &&
              w[0x08FA + 62] == 0xEF && w[0x08FA + 63] == 0xBE && w[0x2210] == 0xAA,
          "bank $7F, row and column buffer ($09BA, $08FA) in their places, nothing else");
    const FieldCarry back = carry_from_wram(w);
    check(back.bank7f == field.bank7f && back.row_buffer == field.row_buffer && back.col_buffer == field.col_buffer,
          "carry_from_wram reads back what carry_to_wram writes");
}

// The handover in the game tick does not throw (sprite/actor.h): actor_chain_valid detects a figure chain in a
// loop or outside the WRAM before the map scene reads the state like a dump.
EVERMORE_TEST(e2e_actor_chain_valid) {
    std::vector<std::uint8_t> w(0x20000, 0);
    check(actor_chain_valid(w), "empty chain");
    const auto put = [&w](std::size_t at, std::uint16_t v) {
        w[at] = static_cast<std::uint8_t>(v);
        w[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    constexpr std::size_t kHead = 0x3DDF, kNext = 0x5E;
    put(kHead, 0x4E89);
    put(0x4E89 + kNext, 0x4F37);
    check(actor_chain_valid(w), "boy and dog");
    put(0x4F37 + kNext, 0x4E89);
    check(!actor_chain_valid(w), "chain in a loop");
    put(0x4F37 + kNext, 0xFFF0);
    put(0xFFF0 + kNext, 0);
    check(actor_chain_valid(w), "figure at the end of bank $7E is still in WRAM");
    check(!actor_chain_valid(std::vector<std::uint8_t>(0x100, 0)), "memory too short");
}

// The map's clock (tests/support.h, PassClock::frame_of): frame in which a pass began; lost ticks are gaps between
// the frames, before and after the recording every frame counts as one pass.
EVERMORE_TEST(e2e_pass_clock_frame_of) {
    evermore::test::PassClock c;
    c.add(10, 100);
    c.add(11, 101);
    c.add(14, 102);  // three frames without a pass
    c.add(15, 103);
    check(c.frame_of(101) == 11 && c.frame_of(102) == 14 && c.frame_of(103) == 15, "passes in the recording");
    check(c.frame_of(99) == 9 && c.frame_of(98) == 8, "before it every frame one pass");
    check(c.frame_of(105) == 17, "after it every frame one pass");
    check(!evermore::test::PassClock{}.frame_of(100).has_value(), "empty clock: no frame");
    evermore::test::PassClock::At at;
    check(c.at(13, at) && at.tick == 101 && at.frames_after == 2, "frame 13 lies in the pass that began in frame 11");
}

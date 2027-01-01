#include "check.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game/game_data.h"
#include "game/input.h"
#include "game_support.h"
#include "support.h"

#include <utility>

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;

EVERMORE_TEST(game_key_gamepad) {
    const std::pair<re::GamepadButton, Pad> layout[] = {{re::kPadUp, Pad::Up},
                                                        {re::kPadDown, Pad::Down},
                                                        {re::kPadLeft, Pad::Left},
                                                        {re::kPadRight, Pad::Right},
                                                        {re::kPadA, Pad::B},
                                                        {re::kPadB, Pad::A},
                                                        {re::kPadX, Pad::Y},
                                                        {re::kPadY, Pad::X},
                                                        {re::kPadStart, Pad::Start},
                                                        {re::kPadBack, Pad::Select},
                                                        {re::kPadLeftShoulder, Pad::L},
                                                        {re::kPadRightShoulder, Pad::R}};
    for (const auto& [button, pad] : layout)
        check(gamepad_buttons({true, button}) == static_cast<std::uint16_t>(pad), "button " + std::to_string(button));

    re::GamepadState state;
    state.present = true;
    state.left_x = -7849;
    state.left_y = 7848;
    check(gamepad_buttons(state) == 0, "inside and at the edge of the dead zone");
    state.left_x = -7850;
    state.left_y = 7850;
    check(gamepad_buttons(state) == (Pad::Left | Pad::Up), "just outside the dead zone");
    state.left_x = 32767;
    state.left_y = -32768;
    state.buttons = re::kPadLeft;
    check(gamepad_buttons(state) == (Pad::Left | Pad::Right | Pad::Down), "opposite directions keep both bits");
    state.present = false;
    check(gamepad_buttons(state) == 0, "a disconnected pad releases everything");
}

EVERMORE_TEST_DATA(game_key_gamepad_log) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return check(false, "load European ROM");
    const Room& room = *data->room(kPrologueMap);
    Game game(*data, std::make_unique<FieldStage>(room, FieldStage::Start{}), GameSetup{});
    evermore::test::FakeKeys keys;
    keys.down[VK_RIGHT] = true;
    int reads = 0;
    const auto read = [&reads] {
        ++reads;
        return re::GamepadState{reads != 2, re::kPadA};
    };
    game.update(keys.query(), 0, read);
    game.update(keys.query(), 3, read);
    const std::uint16_t right = static_cast<std::uint16_t>(Pad::Right);
    check(reads == 3, "one read per step, none between steps");
    check(game.flow().inputs() == std::vector<std::uint16_t>{right | Pad::B, right, right | Pad::B},
          "the log keeps keyboard input as the controller disconnects and reconnects");
}

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "game/field_stage.h"
#include "game/teleport.h"
#include "game_support.h"
#include "scene/pad.h"
#include "script/memory.h"

using namespace evermore;
using evermore::test::check;

namespace {

constexpr int kApproach = 16, kWorkshop = 20, kCutscene = 112;
constexpr std::uint32_t kLook = 0x9A8A69, kSceneDialogue = 0x9BD7B8, kReply = 0x9A8B22;

bool showing(const ScriptMap& map, int room, std::uint32_t next_pc) {
    const auto& vm = map.script();
    return map.map() == room && vm.suspended() && vm.pc() == next_pc && map.text_shown() &&
           !map.text().glyphs.empty() && map.ppu().regs.inidisp == script::kFullBrightness;
}

void check_scene(game::FieldStage& stage, int entry) {
    const ScriptMap& map = *stage.script_map();
    bool looked = false, saw_cutscene = false, finished = false;
    for (int frame = 0; frame < 5000 && !finished && map.script().gap().empty(); ++frame) {
        std::uint16_t buttons = frame % 8 == 3 ? static_cast<std::uint16_t>(Pad::B) : std::uint16_t{0};
        // The approach uses the exit trigger at $9A842E. Once inside, only B advances the dialogue.
        if (entry == kApproach && frame >= 16 && map.map() == kApproach)
            buttons = static_cast<std::uint16_t>(Pad::Right);
        stage.step(buttons);
        looked |= showing(map, kWorkshop, kLook);
        saw_cutscene |= looked && showing(map, kCutscene, kSceneDialogue);
        finished = saw_cutscene && showing(map, kWorkshop, kReply);
    }
    check(finished,
          "workshop entry via map " + std::to_string(entry) +
              " shows the first line, the cutscene, and then the reply with B only; script gap: " + map.script().gap());
}

}  // namespace

EVERMORE_TEST_DATA(report_tinker_cutscene_returns_to_workshop) {
    const auto data = test::game_data(rom_dir);
    if (!data) return test::skip("European ROM missing");
    const auto start = game::new_game_stage(*data);
    if (!start) return check(false, "new-game field is available");
    const auto wram = start->wram();
    std::vector<std::uint8_t> memory(wram.begin(), wram.end());
    memory[script::kVarsA + (0x430 >> 3)] |= 1;     // Workshop approach open ($9A842E).
    memory[script::kVarsA + (0x49D >> 3)] |= 0x20;  // Keep the arrival position ($9A909A).
    memory[0x235F] = 2;  // A carried weapon, as set up by the F10 teleporter and available before this exit.
    const auto approach = start->teleported(kApproach, 347, 200, memory);
    const auto workshop = start->teleported(kWorkshop, 88, 408, std::move(memory));
    if (!approach || !workshop) return check(false, "both starting points are available");
    check_scene(*approach, kApproach);
    check_scene(*workshop, kWorkshop);
}

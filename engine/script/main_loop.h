#pragma once
// Parts of a main loop pass ($8EE417) that operate on script variables. They read and write only game state in VM
// memory, never VRAM or registers.
#include <cstdint>
#include "core/span.h"

#include "script/vm.h"

namespace evermore::script {

// Increment the iteration counter $0B19 (32-bit) once ($8EE417), in the WRAM image of a scene with or without a script
// VM (Vm::count_tick, Kartenszene).
void count_pass(evermore::span<std::uint8_t> memory);

// Camera ($909E98): moves toward ($242B, $242D) by $242F/16 pixels per iteration; $0F3A accumulates fractions. The
// The visible viewport $59/$5B is camera plus shake, clamped to 0 through $08F6/$08F8. If $242B is negative, the
// original camera follows the actor ($909EB5); this is not implemented yet, so the camera stays still.
void move_camera(Vm& vm);

// Shake ($9098AA, before the camera): while $C3 is set, one random step per pass; offset $C5 from the low byte
// of the result, then $C7 from the high byte of $0133, each in the range -a to a ($2409, $240B). carry: carry bit
// into the random generator (in the original, the state after $90A6F4).
void shake_camera(Vm& vm, bool carry = false);

// Map bounds in pixels ($23E9-$23EF), set by the map loader, and the maximum viewport size $08F6/$08F8.
struct MapBounds {
    std::uint16_t left = 0, top = 0, right = 0, bottom = 0;
};
void set_map_bounds(Vm& vm, const MapBounds& b);

// $9094B0: camera and viewport jump to the target ($242B/$242D), clamped to the map.
void place_camera(Vm& vm);

// Fade ($8EE5AE): while bit 15 of $0B83 is set and the screen is on, brightness
// $0106 moves one step per iteration toward the target in the low byte (up to $0B8B).
void step_fade(Vm& vm);

// Start of an iteration ($8EE3FB): if flag $493 is set and Start was pressed again ($0104 bit 12), the game sets
// flag $495. The title scene sets $493 at the start and checks $495 in its loops.
void poll_start(Vm& vm, bool start_pressed);

// The map loop ends after a pass in which flags $493, $494, and $495 are set ($8EE518).
bool title_exit_flags(const Vm& vm);

// Flag $49A, the demo: the title script sets it when nobody pressed START ($93:E753), the enter script of map 49 and
// those of the demo's maps branch on it ($93:E812).
inline constexpr std::uint16_t kDemoFlag = 0x49A;
bool demo_running(const Vm& vm);

// Startup defaults, insofar as scripts read them:
// - Flag $492 = no valid save in SRAM ($808B76 after check $8DC663). The title scene then goes
//   from "Press START" straight to name entry instead of the load menu.
// - Variable $2DD ($2535) = 1 ($808D15). The title scene checks bits 0 and 1 ($93:E455); meaning not yet known.
void init_game_variables(Vm& vm, bool save_present);

// New game after name entry ($808CC1): variables $2258-$2558 are empty except flags $22E9 bit 5, $22EA bit 2 (no
// save), and $22EB bits 1 and 2; slot list is empty; $2535 = 1. Windows are set by script::reset_text_windows,
// actors by ActorEngine::reset_new (scene/actors.h).
void new_game(Vm& vm);

// On entering a map ($808D81): variables $2834-$28FB are cleared (recording: frame 2647, PC $808DAF).
void clear_map_variables(Vm& vm);

}  // namespace evermore::script

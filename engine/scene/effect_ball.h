#pragma once
// The ball an effect script sends from its caster to its target ($919A94, $919823, $9197E5). It always flies at the
// target; an angle that starts at random and that a small controller swings back to 0 makes a bow of it.
// The ball is part of a slot of the longer effect scripts (scene/effect_script): its speed, angles and place are the
// words from +$40 on. The controllers are eight blocks of $1A bytes from $7E3294 on ($8EDF85, $8EDFB2).
// Derivation: docs/slice/ringmenue.md, "Casting a formula".
#include <cstdint>
#include "core/span.h"

#include "script/vm.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"

namespace evermore {

struct BallLaunch {
    std::uint16_t speed = 0;
    // How strongly the angle itself and the sum of all angles so far push back.
    std::uint16_t angle_gain = 0, sum_gain = 0;
};

// Every controller free, for a new map.
void clear_balls(evermore::span<std::uint8_t> wram);
// The ball starts at the feet of caster, for the figure target. False without a free controller.
bool launch_ball(script::Vm& vm, const SpriteRom& rom, ActorBlock& slot, const BallLaunch& launch, std::uint16_t caster,
                 std::uint16_t target);
// One pass of its flight.
void steer_ball(script::Vm& vm, const SpriteRom& rom, ActorBlock& slot, std::uint16_t target);
bool ball_arrived(const script::Vm& vm, const ActorBlock& slot, std::uint16_t target);
void release_ball(script::Vm& vm, const ActorBlock& slot);

// Its place on the map.
std::uint16_t ball_x(const ActorBlock& slot);
std::uint16_t ball_y(const ActorBlock& slot);

}  // namespace evermore

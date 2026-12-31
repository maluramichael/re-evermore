#pragma once
// Game effect list in the scene's WRAM image: eight $2C-byte slots from $7E6387, allocated in a ring ($0EC4).
// It holds projectiles (animation command $4C, $90DCC7: Bazooka Thunder Ball and Guardbot shots) and lightning
// (script command $B5, $90DCE3 with type $90:DB19). Tick $90DE81 runs at the end of figure pass $8FAF5F; projectiles
// enter the display list through $90DBC1, while lightning draws itself during its tick ($91CA79).
//
// Slot (offsets as in the original): +$00..$0B animation block, +$0C attributes, +$10 owner (0 = free), +$14/+$16
// position (projectile: pixels * 16, lightning: pixels), +$18 launch height, +$1A facing, +$1E frames remaining,
// +$20/+$22 velocity (lightning: target), +$24 lightning lifetime, +$26 tick type, +$28 power, +$2A attack type.
#include <cstdint>
#include <string>
#include <vector>
#include "core/span.h"

#include "combat/data.h"
#include "core/bytes.h"
#include "scene/fight.h"
#include "sprite/actor.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"
#include "sprite/sprite_snes.h"

namespace evermore {

namespace effect_list {
inline constexpr std::uint16_t kFirst = 0x6387, kSize = 0x2C, kEnd = 0x64E7, kRing = 0x0EC4;
inline constexpr int kSlots = 8;
}  // namespace effect_list

// $90DC44: free all slots and point the ring at the first one.
void clear_effect_list(evermore::span<std::uint8_t> wram);

// Command $4C ($90DCC7) for figure owner, whose work block is block. Projectile types without reconstruction are listed in
// unsupported.
void launch_projectile(evermore::span<std::uint8_t> wram, const SpriteRom& rom, const combat::CombatRom& tables,
                       const Fight& fight, std::uint16_t owner, const ActorBlock& block, const AnimLaunch& shot,
                       std::string& unsupported);

// Lightning from script command $B5: start, target, and lifetime in map pixels and passes.
struct BoltLaunch {
    std::uint16_t owner = 0;
    std::uint16_t x = 0, y = 0, height = 0;
    std::uint16_t target_x = 0, target_y = 0;
    std::uint16_t life = 0;
    std::uint16_t attributes = 0;  // +$0C: OBJ palette * 2
    std::uint16_t power = 0;       // type +$16 ($90DC8E), 0 = owner's power ($8FBFC0)
    std::uint16_t kind = 0;        // type +$14: attack type
};
// Fill the slot as for projectiles in $90DC58 (owner's facing, power, attack type); fight computes the power.
void add_bolt(evermore::span<std::uint8_t> wram, const BoltLaunch& bolt, const Fight& fight);

// $90DE81: tick every occupied slot. Projectiles move and hit (fight); lightning appends its segments to draws.
// error stays empty when everything is reconstructed; unsupported describes hits that are not reconstructed.
struct EffectTick {
    std::vector<SpriteDraw>& draws;
    std::string error, unsupported;
};
void tick_effects(evermore::span<std::uint8_t> wram, const SpriteRom& rom, Fight& fight, EffectTick& out);

// $90DBC1: projectiles with a sprite, in slot order, for the display list.
std::vector<ShotSprite> projectile_sprites(Bytes wram);

// $80AEAB: direction from (0, 0) to (dx, dy) in 256 steps (0 right, $40 down), using the division unit and table
// $80:8B25; adx and ady are the absolute values ($12, $14).
std::uint16_t aim_direction(const SpriteRom& rom, std::int16_t dx, std::int16_t dy, std::uint16_t& adx,
                            std::uint16_t& ady);

// $80B01C: Geschwindigkeit in Richtung direction mit dem Betrag speed (Sinustabelle $80:88A3).
struct Velocity {
    std::uint16_t x = 0, y = 0;
};
Velocity aimed_velocity(const SpriteRom& rom, std::uint16_t direction, std::uint16_t speed);

}  // namespace evermore

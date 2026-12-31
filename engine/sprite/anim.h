#pragma once
// Actor animation VM (dispatcher $9080D2, jump table $908000, Europe ROM, secret-of-evermore-re
// docs/sprites.md): one tick per actor and frame sets the metasprite pointers, wait counter, loop marker, speed, and
// draw mode from the animation script. Checked call by call against tools/mesen/sprite_anim.lua.
//
// The VM works on the actor block as laid out in WRAM because some opcodes ($32, $39) can write arbitrary fields.
// ActorBlock exposes only named accessors (position, direction, image, script start). Only engine/sprite knows
// the offsets. Opcodes that trigger effects outside animation (movement, hit, projectile, sound) go to the scene's
// AnimHost; effects with no handler ($4B, script calls in $53) are reported in AnimTick::outside.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include "core/span.h"

#include "sprite/actor.h"
#include "sprite/actor_word.h"
#include "sprite/sprite_rom.h"

namespace evermore {

class ActorBlock {
public:
    static constexpr std::size_t kSize = 0xAE;
    std::array<std::uint8_t, kSize> bytes{};  // as in WRAM, for entry and checking

    std::uint16_t get(ActorWord w) const;
    void set(ActorWord w, std::uint16_t v);
    // Word at an arbitrary offset (opcodes $32, $39). Outside the block, reads return 0 and writes do nothing.
    std::uint16_t word(std::size_t at) const;
    void set_word(std::size_t at, std::uint16_t v);
    std::uint16_t x() const;
    std::uint16_t y() const;
    void set_position(std::uint16_t x, std::uint16_t y);
    std::uint8_t facing() const;              // direction * 4 (0 up, 4 right, 8 down, 12 left)
    std::uint32_t body() const;               // upper metasprite, 24 bits
    std::uint32_t feet() const;               // lower metasprite
    std::uint32_t script() const;             // animation script bank and pointer
    void start_script(std::uint32_t script);  // as in $90817B: set pointer and marker, wait 1
    // $908124: like start_script, but a script already running (same marker and bank) stays. true: starts a new one.
    bool switch_script(std::uint32_t script);
    // Actor state used for display (prio_flag as in actor_from_bytes).
    Actor actor(std::uint16_t prio_flag) const;
};

struct AnimTick {
    bool complete = true;               // false: tick was not committed (opcode unimplemented or no terminator)
    std::uint8_t stopped_at = 0;        // opcode where the tick stopped ($FF: 256 opcodes without an end)
    std::string outside;                // triggered, unimplemented effects, e.g. "41 2E "
    std::uint16_t palette_request = 0;  // $4B: palette (pointer in bank $90) for $90CD7F, 0 = none
    std::uint16_t row_palette = 0;      // $49: palette for OBJ row 3 ($90CE9B), 0 = none
    std::uint16_t row2_palette = 0;     // $4A: palette for OBJ row 2 ($90CEB5), 0 = none
    // $53 at loop end with +$88: script VM slot (+$88) gets bits +$8A in +9 ($8CD3D9). 0 = no slot.
    std::uint16_t wake_slot = 0, wake_bits = 0;
};

// Hit box for command $47: center relative to the actor, width, and height.
struct AnimStrike {
    std::int8_t dx = 0, dy = 0;
    std::uint8_t width = 0, height = 0;
};

// Launch for command $4C: projectile set in bank $90, offset from the actor, and height (in 16-pixel units).
struct AnimLaunch {
    std::uint16_t record = 0;
    std::int8_t dx = 0, dy = 0, dz = 0;
};

// The blend of the background palettes ($90D42B): toward 16 colors in bank $90, from one amount to another in steps.
struct ColorBlend {
    std::uint16_t colors = 0, amount = 0, end = 0, step = 0;
};

// Opcodes that trigger effects outside animation and need map or actor state are handled by the scene (scene/player)
// on the block for the current tick. Overriding step, stop, or random enables movement and randomness; the other calls
// are optional (false: tick reports the command in outside).
class AnimHost {
public:
    virtual ~AnimHost() = default;
    virtual void step(ActorBlock& block, std::int8_t operand) = 0;  // $42 ($D08671 via $8FAD02)
    virtual void stop(ActorBlock& block) = 0;                       // $41 ($D086AE)
    // Random $80859B on scene memory (wait time $1F); carry: incoming carry.
    virtual std::uint16_t random(bool carry) = 0;
    virtual bool strike(ActorBlock& /*attacker*/, const AnimStrike& /*box*/) { return false; }  // $47 ($8FB597)
    virtual bool launch(ActorBlock& /*owner*/, const AnimLaunch& /*shot*/) { return false; }    // $4C ($90DCC7)
    virtual bool sound(std::uint16_t /*command*/) { return false; }                             // $2E ($8C8662)
    virtual std::optional<std::uint16_t> flight_height() { return std::nullopt; }               // $0E98, for $44
    // $5F ($908989): the block is an effect that flies; it goes on and is drawn at its place with the new picture.
    virtual bool fly(ActorBlock& /*block*/) { return false; }
    virtual bool blend(const ColorBlend& /*to*/) { return false; }  // $3E ($908AAC)
    // The slot of a figure's segments ($57 to $59), empty without one.
    virtual evermore::span<std::uint8_t> segment_slot(std::uint16_t /*address*/) { return {}; }
    virtual bool idle_timer() { return false; }  // $51 ($8FB23E): set timer $1466 from the random number
    // $3F, $40 ($9088C1, $9088F8): command $30 with value, parameters for the next sound.
    virtual bool sound_params(std::uint16_t /*value*/) { return false; }
    // $48 ($908815): the actor is on ground that ends the action ($8FB885). True when its standing image is ready;
    // tick resumes at its saved pointer. Empty without a scene.
    virtual std::optional<bool> end_on_ground(ActorBlock& /*block*/) { return std::nullopt; }
    // $4F at 0 HP ($9084C4): true if the actor now has another script; tick continues in that script.
    virtual bool die(ActorBlock& /*block*/) { return false; }
    // $53 at 0 HP ($9083D8): script means death script +$66 is pending. With monster, the actor leaves the chain
    // ($8FB28F). Without a scene the tick reports the command in outside.
    virtual bool gone(ActorBlock& /*block*/, bool /*script*/, bool /*monster*/) { return false; }
    // partner actor word +$80 for $54; empty without a scene.
    virtual std::optional<std::uint16_t> partner_word(std::uint16_t /*partner*/, ActorWord /*field*/) {
        return std::nullopt;
    }
};

// One tick for the actor at WRAM location entity (the VM distinguishes actors by address, $D083ED, $D08926). Only
// complete ticks change block. Without a host, tick reports $41, $42, and other effects in
// outside.
AnimTick anim_tick(const SpriteRom& rom, ActorBlock& block, std::uint16_t entity, AnimHost* host = nullptr);

}  // namespace evermore

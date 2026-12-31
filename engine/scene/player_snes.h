#pragma once
// SNES output for characters on a map with a player character: builds sprite_snes commands each frame from the WRAM
// image (characters, HUD character, camera) in original order: transfer in the NMI, slot aging ($808F84), share of the
// tile animation load budget ($90A288), HUD character directly ($8FC615 -> $809032), display list with characters
// and projectiles ($8FC5B3, $90DBC1 -> $8096BA), and finalization ($808FED). Checked frame by frame against
// Mesen captures (tests/test_movement.cpp). Output without SNES limits draws the same characters directly.
#include <cstdint>
#include "core/span.h"

#include "gfx/ppu.h"
#include "scene/player.h"
#include "sprite/sprite_snes.h"

namespace evermore {

class PlayerSnes {
public:
    explicit PlayerSnes(evermore::span<const std::uint8_t> rom) : sprites_(rom) {}
    // Restore from a dump: tables from WRAM, PPU state (OAM, sprite VRAM) from OAM and VRAM dumps.
    void restore(evermore::span<const std::uint8_t> wram, evermore::span<const std::uint8_t> vram,
                 evermore::span<const std::uint8_t> oam);
    // Inherit from the previous scene: sprite data and OAM as held by the PPU (leftovers remain until a
    // character reuses the slot).
    void inherit(evermore::span<const std::uint8_t> vram, evermore::span<const std::uint8_t> oam);
    // Map loader ($808E99 from $9092A5): reset slot tables, shadow, and OAM.
    void full_init() { sprites_.full_init(); }
    // Frame start: send the previous frame's queued data to the PPU, then age the slots.
    void begin_frame();
    // After character logic (FieldActors::tick on wram) and tile animation (tiles_left: remaining counter $90A1B9,
    // 10 minus frame changes). effects: directly drawn segments from the character pass (flashes, $91CA8D), before the
    // tile animation budget. shots: the main loop alone puts projectiles and effect images in the display list
    // ($90DBC1 from $8EE469, $9198EE); they are not visible in the ring menu. numbers: damage numbers,
    // drawn after the HUD character and before the display list ($90D800 from $8EE46D).
    // hud: FieldActors::hud_draws, captured with the characters: before the pass's effect scripts.
    void compose(evermore::span<const HudFigure> hud, evermore::span<const Actor> figures, const ActorView& view,
                 int tiles_left, evermore::span<const SpriteDraw> effects = {},
                 evermore::span<const ShotSprite> shots = {}, evermore::span<const SpriteDraw> numbers = {});
    // One pass for a menu screen: these characters only, without the HUD character or map characters.
    void compose_menu(evermore::span<const SpriteDraw> draws);
    // Write OAM and sprite data ($C000-$FFFF) to the frame state.
    void write(PpuState& s) const { sprites_.write(s); }
    const SpriteSnes& sprites() const { return sprites_; }
    // Flight (scene/flight_snes) builds its image with the same slots and shadow.
    SpriteSnes& sprites() { return sprites_; }

private:
    SpriteSnes sprites_;
};

}  // namespace evermore

#pragma once
// SNES flight output (state: scene/flight): Mode 7 map and fixed graphics in VRAM, registers, colors and the
// jet through sprite_snes. This matches the original's output. A renderer without SNES limits can draw the
// rotated map and jet directly from state.
#include <cstdint>

#include "gfx/ppu.h"
#include "scene/flight.h"
#include "sprite/sprite_snes.h"

namespace evermore {

class FlightSnes {
public:
    // Setup ($80BE30, $80C192) on the before frame. VRAM and registers retain anything the flight leaves untouched.
    // Sprite allocation starts fresh, with fixed graphics slots reserved.
    // nmi_count ($0100) selects the blinking radar color.
    FlightSnes(const FlightData& data, const PpuState& before, SpriteSnes& sprites, std::uint16_t nmi_count);

    // End of a pass: Write the jet and radar to the OAM shadow.
    void draw(const Flight& flight, SpriteSnes& sprites) const;

    // SNES-format frame as shown by the NMI after the last pass.
    void compose(const Flight& flight, std::uint8_t inidisp, const SpriteSnes& sprites, PpuState& out) const;

private:
    void hide_radar(SpriteSnes& sprites) const;

    PpuState base_;
    std::uint16_t radar_color_;
};

}  // namespace evermore

#pragma once
// Writes to PPU registers $2100-$2133 as accepted by the hardware.
//
// Scenes build frame state by performing the same register writes as the game in the same order
// (for example the copy of shadow registers in NMI handler $80823E). This also makes registers written twice
// match byte for byte: scroll registers share a latch, Mode 7 registers ($211B-$2120, $210D,
// $210E) share another, and $2132 sets the fixed color per channel. The oracle script
// secret-of-evermore-re/tools/mesen/title_dump.lua rebuilds the registers by the same rules from CPU writes. As in the
// slice oracle (docs/slice.md), Mode 7 values are 16-bit words as written; the hardware uses only the low 13 bits of
// m7x, m7y, m7hofs, m7vofs.
#include <cstdint>

#include "gfx/ppu.h"

namespace evermore {

class PpuRegWriter {
public:
    // One byte to $2100-$2133. Data ports (VRAM, CGRAM, OAM) and unknown addresses are ignored.
    void write(PpuRegs& r, unsigned addr, std::uint8_t v);
    // Two consecutive writes, low byte first (scroll and Mode 7 registers).
    void write_pair(PpuRegs& r, unsigned addr, std::uint16_t v) {
        write(r, addr, static_cast<std::uint8_t>(v));
        write(r, addr, static_cast<std::uint8_t>(v >> 8));
    }

private:
    void write_scroll(PpuRegs& r, unsigned addr, std::uint8_t v);
    void write_mode7(std::int16_t& dst, std::uint8_t v);

    std::uint8_t bg_latch_ = 0;  // shared latch for BG scroll registers
    std::uint8_t h_latch_ = 0;   // low three bits of the last HOFS value
    std::uint8_t m7_latch_ = 0;  // latch for Mode 7 registers
};

}  // namespace evermore

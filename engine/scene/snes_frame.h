#pragma once
// Shared SNES rendering for menu scenes (title, name entry and load menu): NMI shadow registers, tilemap mirror,
// palette uploads and mosaic flashing. Input is in scene/pad.h.
#include <array>
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "gfx/ppu.h"
#include "scene/ppu_writer.h"

namespace evermore {

// $8CBF53: mosaic on all layers, size 1 through 5 and back, one step per frame.
constexpr std::array<std::uint8_t, 10> kMosaicFlash = {0x1F, 0x2F, 0x3F, 0x4F, 0x5F, 0x4F, 0x3F, 0x2F, 0x1F, 0x00};

// Shadow registers written to the PPU every frame by NMI handler $808256-$80838B.
struct NmiShadows {
    std::uint8_t inidisp = 0x8F;
    std::array<std::uint16_t, 4> hofs{}, vofs{};
    std::uint8_t w12sel = 0, w34sel = 0, wobjsel = 0;

    static NmiShadows from(const PpuRegs& r);
    // Match the handler order to preserve scroll register write latches.
    void write(PpuRegs& r, PpuRegWriter& w) const;
};

// Tilemap mirror $7F:C800 for the window layer, stored at its VRAM byte address (word $0800) so the border and
// tilemap drawing code (text/window_snes.h) can address it like VRAM.
class TilemapMirror {
public:
    TilemapMirror() : mem_(0x10000, 0) {}
    evermore::span<std::uint8_t> map() { return mem_; }
    // $8CB3B2: all 1024 entries are $0FFF.
    void fill();
    // $8CB397: 0x700 bytes (tilemap rows 0-27) to VRAM.
    void upload(evermore::span<std::uint8_t> vram) const;

private:
    std::vector<std::uint8_t> mem_;
};

// Window system base ($8CAED7), loaded the same way by the title and menus: window pattern 0 and text colors.
struct WindowBaseData {
    std::vector<std::uint8_t> pattern_tiles;   // $C4:1FF4, 0xA0 bytes -> VRAM word $0B80
    std::vector<std::uint8_t> pattern_tiles2;  // $C4:2054, 0x10 bytes -> VRAM word $1F40
    std::vector<std::uint8_t> pal_text;        // $C4:24E4, colors 0-3
    std::vector<std::uint8_t> pal_pattern;     // $C4:24C4, colors 4-7 ($8C:B03B[0])
};
// Throws at the extraction boundary if the ROM is too short.
WindowBaseData read_window_base(evermore::span<const std::uint8_t> rom);
constexpr std::size_t kVramPatternTiles = 0x0B80 * 2, kVramPatternTiles2 = 0x1F40 * 2;  // Byte addresses

// $8CB3C5: the tilemap mirror fill word comes from the Mode 7 multiplier (value * 1 via $2134). The registers
// retain the written bytes.
void fill_multiply(PpuRegs& r, PpuRegWriter& w, std::uint16_t value);
constexpr std::uint16_t kMirrorFill = 0x0FFF;  // Empty mirror entry ($8CB3B2)

// Write colors (BGR555, two bytes per color) to CGRAM starting at color first.
void put_palette(std::array<std::uint16_t, 256>& cgram, int first, evermore::span<const std::uint8_t> colors);
// Write bytes to VRAM starting at byte address `at`, clamped to the end of VRAM.
void put_vram(evermore::span<std::uint8_t> vram, std::size_t at, evermore::span<const std::uint8_t> data);

}  // namespace evermore

#include "scene/snes_frame.h"

#include <algorithm>

#include "text/rom_read.h"

namespace evermore {

NmiShadows NmiShadows::from(const PpuRegs& r) {
    NmiShadows s;
    s.inidisp = r.inidisp;
    s.hofs = r.hofs;
    s.vofs = r.vofs;
    s.w12sel = r.w12sel;
    s.w34sel = r.w34sel;
    s.wobjsel = r.wobjsel;
    return s;
}

void NmiShadows::write(PpuRegs& r, PpuRegWriter& w) const {
    w.write(r, 0x2100, inidisp);
    w.write_pair(r, 0x2113, hofs[3]);
    w.write_pair(r, 0x2114, vofs[3]);
    w.write_pair(r, 0x2111, hofs[2]);
    w.write_pair(r, 0x2112, vofs[2]);
    w.write_pair(r, 0x210F, hofs[1]);
    w.write_pair(r, 0x2110, vofs[1]);
    w.write_pair(r, 0x210D, hofs[0]);
    w.write_pair(r, 0x210E, vofs[0]);
    w.write(r, 0x2123, w12sel);
    w.write(r, 0x2124, w34sel);
    w.write(r, 0x2125, wobjsel);
}

void TilemapMirror::fill() {
    for (int i = 0; i < 1024; ++i) {
        mem_[0x1000 + 2 * static_cast<std::size_t>(i)] = 0xFF;
        mem_[0x1000 + 2 * static_cast<std::size_t>(i) + 1] = 0x0F;
    }
}

void TilemapMirror::upload(evermore::span<std::uint8_t> vram) const {
    std::copy(mem_.begin() + 0x1000, mem_.begin() + 0x1700, vram.begin() + 0x1000);
}

WindowBaseData read_window_base(evermore::span<const std::uint8_t> rom) {
    constexpr std::uint32_t kPatternTiles = 0xC41FF4, kPatternTiles2 = 0xC42054;
    constexpr std::uint32_t kPalText = 0xC424E4, kPalPattern = 0xC424C4;
    WindowBaseData d;
    d.pattern_tiles = rom_bytes(rom, rom_offset(kPatternTiles), 0xA0);
    d.pattern_tiles2 = rom_bytes(rom, rom_offset(kPatternTiles2), 0x10);
    d.pal_text = rom_bytes(rom, rom_offset(kPalText), 8);
    d.pal_pattern = rom_bytes(rom, rom_offset(kPalPattern), 8);
    return d;
}

void fill_multiply(PpuRegs& r, PpuRegWriter& w, std::uint16_t value) {
    w.write(r, 0x211B, static_cast<std::uint8_t>(value));
    w.write(r, 0x211B, static_cast<std::uint8_t>(value >> 8));
    w.write(r, 0x211C, 0x01);
}

void put_palette(std::array<std::uint16_t, 256>& cgram, int first, evermore::span<const std::uint8_t> colors) {
    for (std::size_t i = 0; i + 1 < colors.size() && first + static_cast<int>(i / 2) < 256; i += 2)
        cgram[static_cast<std::size_t>(first) + i / 2] = static_cast<std::uint16_t>(colors[i] | colors[i + 1] << 8);
}

void put_vram(evermore::span<std::uint8_t> vram, std::size_t at, evermore::span<const std::uint8_t> data) {
    for (std::size_t i = 0; i < data.size() && at + i < vram.size(); ++i) vram[at + i] = data[i];
}

}  // namespace evermore

#include "scene/ppu_writer.h"

#include <array>

namespace evermore {

namespace {

struct ByteRegister {
    unsigned addr;
    std::uint8_t PpuRegs::* field;
};

// Registers that take the written byte as it is.
constexpr std::array<ByteRegister, 23> kByteRegisters{{
    {0x2100, &PpuRegs::inidisp}, {0x2101, &PpuRegs::obsel},   {0x2105, &PpuRegs::bgmode}, {0x2106, &PpuRegs::mosaic},
    {0x210B, &PpuRegs::bg12nba}, {0x210C, &PpuRegs::bg34nba}, {0x211A, &PpuRegs::m7sel},  {0x2123, &PpuRegs::w12sel},
    {0x2124, &PpuRegs::w34sel},  {0x2125, &PpuRegs::wobjsel}, {0x2126, &PpuRegs::wh0},    {0x2127, &PpuRegs::wh1},
    {0x2128, &PpuRegs::wh2},     {0x2129, &PpuRegs::wh3},     {0x212A, &PpuRegs::wbglog}, {0x212B, &PpuRegs::wobjlog},
    {0x212C, &PpuRegs::tm},      {0x212D, &PpuRegs::ts},      {0x212E, &PpuRegs::tmw},    {0x212F, &PpuRegs::tsw},
    {0x2130, &PpuRegs::cgwsel},  {0x2131, &PpuRegs::cgadsub}, {0x2133, &PpuRegs::setini},
}};

// $211B-$2120 in address order.
constexpr std::array<std::int16_t PpuRegs::*, 6> kMode7Registers{&PpuRegs::m7a, &PpuRegs::m7b, &PpuRegs::m7c,
                                                                 &PpuRegs::m7d, &PpuRegs::m7x, &PpuRegs::m7y};

std::uint16_t fixed_color(std::uint16_t old, std::uint8_t v) {
    const unsigned c = v & 0x1Fu;
    unsigned f = old;
    if (v & 0x20) f = (f & ~0x001Fu) | c;
    if (v & 0x40) f = (f & ~0x03E0u) | (c << 5);
    if (v & 0x80) f = (f & ~0x7C00u) | (c << 10);
    return static_cast<std::uint16_t>(f);
}

}  // namespace

void PpuRegWriter::write(PpuRegs& r, unsigned addr, std::uint8_t v) {
    if (addr >= 0x2107 && addr <= 0x210A) {
        r.bgsc[addr - 0x2107] = v;
    } else if (addr >= 0x210D && addr <= 0x2114) {
        write_scroll(r, addr, v);
    } else if (addr >= 0x211B && addr <= 0x2120) {
        write_mode7(r.*kMode7Registers[addr - 0x211B], v);
    } else if (addr == 0x2132) {
        r.fixed_color = fixed_color(r.fixed_color, v);
    } else {
        for (const ByteRegister& reg : kByteRegisters)
            if (reg.addr == addr) r.*reg.field = v;
    }
}

// $210D-$2114: HOFS at odd, VOFS at even addresses, BG1 also feeds M7HOFS and M7VOFS.
void PpuRegWriter::write_scroll(PpuRegs& r, unsigned addr, std::uint8_t v) {
    const unsigned n = (addr - 0x210D) >> 1;
    if ((addr & 1) != 0) {
        r.hofs[n] = static_cast<std::uint16_t>(((v << 8) | (bg_latch_ & ~7u) | (h_latch_ & 7u)) & 0x3FF);
        bg_latch_ = h_latch_ = v;
        if (addr == 0x210D) write_mode7(r.m7hofs, v);
    } else {
        r.vofs[n] = static_cast<std::uint16_t>(((v << 8) | bg_latch_) & 0x3FF);
        bg_latch_ = v;
        if (addr == 0x210E) write_mode7(r.m7vofs, v);
    }
}

void PpuRegWriter::write_mode7(std::int16_t& dst, std::uint8_t v) {
    dst = static_cast<std::int16_t>((v << 8) | m7_latch_);
    m7_latch_ = v;
}

}  // namespace evermore

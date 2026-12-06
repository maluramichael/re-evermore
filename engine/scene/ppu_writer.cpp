#include "scene/ppu_writer.h"

namespace evermore {

void PpuRegWriter::write(PpuRegs& r, unsigned addr, std::uint8_t v) {
    const auto m7 = [&](std::int16_t& dst) {
        dst = static_cast<std::int16_t>((v << 8) | m7_latch_);
        m7_latch_ = v;
    };
    switch (addr) {
        case 0x2100:
            r.inidisp = v;
            break;
        case 0x2101:
            r.obsel = v;
            break;
        case 0x2105:
            r.bgmode = v;
            break;
        case 0x2106:
            r.mosaic = v;
            break;
        case 0x2107:
        case 0x2108:
        case 0x2109:
        case 0x210A:
            r.bgsc[addr - 0x2107] = v;
            break;
        case 0x210B:
            r.bg12nba = v;
            break;
        case 0x210C:
            r.bg34nba = v;
            break;
        case 0x210D:
        case 0x210F:
        case 0x2111:
        case 0x2113: {
            const unsigned n = (addr - 0x210D) >> 1;
            r.hofs[n] = static_cast<std::uint16_t>(((v << 8) | (bg_latch_ & ~7u) | (h_latch_ & 7u)) & 0x3FF);
            bg_latch_ = h_latch_ = v;
            if (addr == 0x210D) {
                r.m7hofs = static_cast<std::int16_t>((v << 8) | m7_latch_);
                m7_latch_ = v;
            }
            break;
        }
        case 0x210E:
        case 0x2110:
        case 0x2112:
        case 0x2114: {
            const unsigned n = (addr - 0x210E) >> 1;
            r.vofs[n] = static_cast<std::uint16_t>(((v << 8) | bg_latch_) & 0x3FF);
            bg_latch_ = v;
            if (addr == 0x210E) {
                r.m7vofs = static_cast<std::int16_t>((v << 8) | m7_latch_);
                m7_latch_ = v;
            }
            break;
        }
        case 0x211A:
            r.m7sel = v;
            break;
        case 0x211B:
            m7(r.m7a);
            break;
        case 0x211C:
            m7(r.m7b);
            break;
        case 0x211D:
            m7(r.m7c);
            break;
        case 0x211E:
            m7(r.m7d);
            break;
        case 0x211F:
            m7(r.m7x);
            break;
        case 0x2120:
            m7(r.m7y);
            break;
        case 0x2123:
            r.w12sel = v;
            break;
        case 0x2124:
            r.w34sel = v;
            break;
        case 0x2125:
            r.wobjsel = v;
            break;
        case 0x2126:
            r.wh0 = v;
            break;
        case 0x2127:
            r.wh1 = v;
            break;
        case 0x2128:
            r.wh2 = v;
            break;
        case 0x2129:
            r.wh3 = v;
            break;
        case 0x212A:
            r.wbglog = v;
            break;
        case 0x212B:
            r.wobjlog = v;
            break;
        case 0x212C:
            r.tm = v;
            break;
        case 0x212D:
            r.ts = v;
            break;
        case 0x212E:
            r.tmw = v;
            break;
        case 0x212F:
            r.tsw = v;
            break;
        case 0x2130:
            r.cgwsel = v;
            break;
        case 0x2131:
            r.cgadsub = v;
            break;
        case 0x2132: {
            const unsigned c = v & 0x1Fu;
            unsigned f = r.fixed_color;
            if (v & 0x20) f = (f & ~0x001Fu) | c;
            if (v & 0x40) f = (f & ~0x03E0u) | (c << 5);
            if (v & 0x80) f = (f & ~0x7C00u) | (c << 10);
            r.fixed_color = static_cast<std::uint16_t>(f);
            break;
        }
        case 0x2133:
            r.setini = v;
            break;
        default:
            break;
    }
}

}  // namespace evermore

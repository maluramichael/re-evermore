#include "codec/codecs.h"

#include <stdexcept>

namespace evermore {
namespace {

std::uint8_t at(Bytes rom, std::size_t i) {
    if (i >= rom.size()) throw std::out_of_range("read past the end of the ROM");
    return rom[i];
}

}  // namespace

std::vector<std::uint8_t> lzss_decompress(Bytes rom, std::size_t src) {
    if (at(rom, src) != 0x03) throw std::runtime_error("LZSS block expected (opcode 3)");
    const std::size_t size = at(rom, src + 1) | at(rom, src + 2) << 8;
    std::size_t p = src + 3;
    unsigned bitbuf = 0, nbits = 0;
    auto bit = [&]() -> unsigned {
        if (nbits == 0) {
            bitbuf = at(rom, p++);
            nbits = 8;
        }
        --nbits;
        return (bitbuf >> nbits) & 1;
    };
    auto bits = [&](int n) {
        unsigned v = 0;
        for (int i = 0; i < n; ++i) v = (v << 1) | bit();
        return v;
    };
    std::uint8_t ring[0x1000] = {};
    unsigned wp = 0;
    std::vector<std::uint8_t> out;
    out.reserve(size);
    while (out.size() < size) {
        if (bit()) {
            const auto b = static_cast<std::uint8_t>(bits(8));
            out.push_back(b);
            ring[wp] = b;
            wp = (wp + 1) & 0xFFF;
        } else {
            const unsigned tok = bits(16), v = tok >> 4;
            if (v == 0) break;
            const unsigned pos = v - 1, len = (tok & 0x0F) + 2;
            for (unsigned i = 0; i < len; ++i) {
                const std::uint8_t b = ring[(pos + i) & 0xFFF];
                out.push_back(b);
                ring[wp] = b;
                wp = (wp + 1) & 0xFFF;
            }
        }
    }
    out.resize(size);
    return out;
}

std::vector<std::uint16_t> grid_decompress(Bytes rom, std::size_t src, int width, int height, unsigned fc4) {
    // Nachbau von soe/mapbake.py::_Op7: das WRAM-Fenster in Bank $7F als Bytefeld, Register wie im Original.
    if (at(rom, src) != 0x07) throw std::runtime_error("grid block expected (opcode 7)");
    const unsigned faa = static_cast<unsigned>(width * height * 2);  // BASE: Ende des Rasters
    const unsigned f48 = static_cast<unsigned>(width * 2);           // Zeilenlänge in Byte
    std::vector<std::uint8_t> mem(0x20000, 0);
    auto rd = [&](unsigned a) -> unsigned { return mem[a & 0x1FFFF] | mem[(a + 1) & 0x1FFFF] << 8; };
    auto wr = [&](unsigned a, unsigned v) {
        mem[a & 0x1FFFF] = static_cast<std::uint8_t>(v);
        mem[(a + 1) & 0x1FFFF] = static_cast<std::uint8_t>(v >> 8);
    };
    // Vorbelegung: jeder Eintrag zeigt auf sich selbst (fac = faa << 3 wie im Python-Port).
    unsigned x = faa;
    for (unsigned k = 0; k < ((faa << 3) >> 3) + 1; ++k) {
        for (unsigned o : {0u, 2u, 4u, 6u}) wr(x + o, x & 0xFFFF);
        x = (x + 8) & 0xFFFF;
    }
    unsigned C = ((fc4 << 3) + faa) & 0xFFFF, E = fc4, T10 = 1, T14 = 0;
    for (unsigned a = fc4; a; a >>= 1) {
        T10 = (T10 << 1) & 0xFFFF;
        ++T14;
    }
    const std::size_t p0 = src + 3;
    std::size_t bi = 0;
    unsigned reg26 = faa, reg12 = faa, Y = 0;
    auto peek = [&](unsigned n) {
        unsigned v = 0;
        for (unsigned k = 0; k < n; ++k) {
            const std::size_t b = bi + k;
            v = (v << 1) | ((at(rom, p0 + (b >> 3)) >> (7 - (b & 7))) & 1);
        }
        return v;
    };
    auto update = [&](unsigned word) {
        unsigned a = word;
        if (Y >= f48) {
            if (a != rd(reg26 + 4)) {
                wr(reg26 + 4, rd(reg26));
                a = rd(Y);
            }
            wr(reg26, a);
        }
        a = word;
        if (a != rd(reg12 + 6)) {
            wr(reg12 + 6, rd(reg12 + 2));
            a = rd(Y);
        }
        wr(reg12 + 2, a);
        reg12 = a;
        Y += 2;
        if (Y >= f48) reg26 = rd(Y - f48);
    };
    std::vector<std::uint16_t> out;
    out.reserve(faa / 2);
    int guard = 0;
    while (Y != faa) {
        if (++guard > 400000) throw std::runtime_error("grid codec does not terminate");
        const unsigned top5 = peek(5);
        unsigned w;
        if (top5 < 4) {
            bi += 3;
            w = rd(reg12 + 2);
        } else if (top5 == 4) {
            bi += 5;
            w = rd(reg26 + 4);
        } else if (top5 == 5) {
            bi += 5;
            w = rd(reg12 + 6);
        } else if (top5 < 8) {
            bi += 4;
            w = C;
            C = (C + 8) & 0xFFFF;
            E = (E + 1) & 0xFFFF;
            if (E & T10) {
                T10 = (T10 << 1) & 0xFFFF;
                ++T14;
            }
        } else if (top5 < 16) {
            bi += 2;
            const unsigned idx = peek(T14);
            bi += T14;
            w = (faa + idx * 8) & 0xFFFF;
        } else {
            bi += 1;
            w = rd(reg26);
        }
        wr(Y, w);
        out.push_back(static_cast<std::uint16_t>(w));
        update(w);
    }
    return out;
}

std::vector<std::uint8_t> tile_decompress(Bytes rom, std::size_t src) {
    constexpr std::size_t kSize = 128;
    std::vector<std::uint8_t> out(kSize, 0);
    const std::uint8_t info = at(rom, src);
    if (!(info & 0x80)) {
        std::size_t words = (info & 0x7F) + 1u;
        if (words > kSize / 2) words = 64;
        const std::size_t n = words * 2;
        for (std::size_t i = 0; i < n; ++i) out[i] = at(rom, src + 1 + i);
        for (std::size_t i = n; i < kSize; i += 2) {
            out[i] = out[i - 2];
            out[i + 1] = out[i - 1];
        }
        return out;
    }
    std::size_t data = src + (info & 0x7F), cmd = src + 1, op = 0;
    bool second = false;
    auto read4 = [&]() -> unsigned {
        const std::uint8_t v = at(rom, cmd);
        const unsigned r = second ? (v & 0x0F) : (v >> 4);
        if (second) ++cmd;
        second = !second;
        return r;
    };
    auto prev = [&](std::size_t i) -> std::uint8_t { return i < 2 ? 0 : out[i - 2]; };
    while (op < kSize) {
        std::uint8_t ind = at(rom, data++);
        for (int b = 0; b < 8 && op < kSize; ++b, ind = static_cast<std::uint8_t>(ind << 1)) {
            if (!(ind & 0x80)) {
                out[op] = at(rom, data);
                out[op + 1] = at(rom, data + 1);
                data += 2;
                op += 2;
                continue;
            }
            const unsigned mode = read4();
            switch (mode) {
            case 0: out[op] = 0x00; out[op + 1] = 0x00; op += 2; break;
            case 1: out[op] = 0xFF; out[op + 1] = 0x00; op += 2; break;
            case 2: out[op] = 0x00; out[op + 1] = 0xFF; op += 2; break;
            case 3: out[op] = 0xFF; out[op + 1] = 0xFF; op += 2; break;
            case 4: out[op] = at(rom, data++); out[op + 1] = 0x00; op += 2; break;
            case 5: out[op] = at(rom, data++); out[op + 1] = 0xFF; op += 2; break;
            case 6: out[op] = 0x00; out[op + 1] = at(rom, data++); op += 2; break;
            case 7: out[op] = 0xFF; out[op + 1] = at(rom, data++); op += 2; break;
            case 8: { const std::uint8_t v = at(rom, data++); out[op] = v; out[op + 1] = v; op += 2; break; }
            case 9: case 10: case 11: case 12: {
                const unsigned n = mode - 8 + (mode == 12 ? read4() : 0);
                for (unsigned k = 0; k < n && op < kSize; ++k) {
                    out[op] = prev(op);
                    out[op + 1] = op < 2 ? 0 : out[op - 1];
                    op += 2;
                }
                break;
            }
            case 13: out[op] = prev(op); out[op + 1] = at(rom, data++); op += 2; break;
            case 14: out[op] = at(rom, data++); out[op + 1] = prev(op + 1); op += 2; break;
            case 15: { const std::uint8_t v = at(rom, data++); out[op] = v; out[op + 1] = static_cast<std::uint8_t>(v ^ 0xFF); op += 2; break; }
            }
        }
    }
    return out;
}

}  // namespace evermore

#include "codec/codecs.h"

#include <cstdio>
#include <stdexcept>
#include <string>

namespace evermore {
namespace {

// Error text with file offset of the block, for example "LZSS block expected (opcode 3) at offset 0x1C2F40".
std::runtime_error block_error(const char* what, std::size_t offset) {
    char text[32];
    std::snprintf(text, sizeof(text), " at offset 0x%06zX", offset);
    return std::runtime_error(what + std::string(text));
}

// State of the grid codec ($8C9EFA), rebuild of soe/mapbake.py::_Op7: the WRAM window in bank $7F as byte field,
// registers as in the original. In brackets the names from the Python port (direct page of the original).
class GridDecoder {
public:
    GridDecoder(Bytes rom, std::size_t src, int width, int height, unsigned fc4)
        : rom_(rom),
          src_(src),
          bits_(src + 3),
          base_(static_cast<unsigned>(width * height * 2)),
          row_bytes_(static_cast<unsigned>(width * 2)),
          mem_(0x20000, 0),
          next_stamp_(((fc4 << 3) + base_) & 0xFFFF),
          stamp_count_(fc4),
          above_(base_),
          left_(base_) {
        // Preset: every entry points to itself (fac = faa << 3 as in the Python port).
        unsigned x = base_;
        for (unsigned k = 0; k < ((base_ << 3) >> 3) + 1; ++k) {
            for (unsigned o : {0u, 2u, 4u, 6u}) write(x + o, x & 0xFFFF);
            x = (x + 8) & 0xFFFF;
        }
        for (unsigned a = fc4; a; a >>= 1) {
            index_limit_ = (index_limit_ << 1) & 0xFFFF;
            ++index_bits_;
        }
    }

    std::vector<std::uint16_t> run() {
        std::vector<std::uint16_t> out;
        out.reserve(base_ / 2);
        int guard = 0;
        while (pos_ != base_) {
            if (++guard > 400000) throw block_error("grid codec does not terminate", src_);
            const unsigned w = next_word();
            write(pos_, w);
            out.push_back(static_cast<std::uint16_t>(w));
            link(w);
        }
        return out;
    }

private:
    unsigned read(unsigned a) const { return mem_[a & 0x1FFFF] | mem_[(a + 1) & 0x1FFFF] << 8; }
    void write(unsigned a, unsigned v) {
        mem_[a & 0x1FFFF] = static_cast<std::uint8_t>(v);
        mem_[(a + 1) & 0x1FFFF] = static_cast<std::uint8_t>(v >> 8);
    }

    // The next n bits of the stream (MSB first), without advancing.
    unsigned peek(unsigned n) const {
        unsigned v = 0;
        for (unsigned k = 0; k < n; ++k) {
            const std::size_t b = bit_ + k;
            v = (v << 1) | ((read_u8(rom_, bits_ + (b >> 3)) >> (7 - (b & 7))) & 1);
        }
        return v;
    }

    // A word after the prefix of the next five bits: as left, as top right, references from the chains, new
    // stamp or an index into the known stamps.
    unsigned next_word() {
        const unsigned top5 = peek(5);
        if (top5 < 4) {
            bit_ += 3;
            return read(left_ + 2);
        }
        if (top5 == 4) {
            bit_ += 5;
            return read(above_ + 4);
        }
        if (top5 == 5) {
            bit_ += 5;
            return read(left_ + 6);
        }
        if (top5 < 8) {
            bit_ += 4;
            const unsigned w = next_stamp_;
            next_stamp_ = (next_stamp_ + 8) & 0xFFFF;
            stamp_count_ = (stamp_count_ + 1) & 0xFFFF;
            if (stamp_count_ & index_limit_) {
                index_limit_ = (index_limit_ << 1) & 0xFFFF;
                ++index_bits_;
            }
            return w;
        }
        if (top5 < 16) {
            bit_ += 2;
            const unsigned idx = peek(index_bits_);
            bit_ += index_bits_;
            return (base_ + idx * 8) & 0xFFFF;
        }
        bit_ += 1;
        return read(above_);
    }

    // Update the chains of the neighbours (top and left), then one cell further.
    void link(unsigned word) {
        unsigned a = word;
        if (pos_ >= row_bytes_) {
            if (a != read(above_ + 4)) {
                write(above_ + 4, read(above_));
                a = read(pos_);
            }
            write(above_, a);
        }
        a = word;
        if (a != read(left_ + 6)) {
            write(left_ + 6, read(left_ + 2));
            a = read(pos_);
        }
        write(left_ + 2, a);
        left_ = a;
        pos_ += 2;
        if (pos_ >= row_bytes_) above_ = read(pos_ - row_bytes_);
    }

    Bytes rom_;
    std::size_t src_;      // opcode byte, for error texts
    std::size_t bits_;     // start of the bit stream (p0)
    std::size_t bit_ = 0;  // bits read (bi)
    unsigned base_;        // end of the grid in the window, base of the stamps (faa)
    unsigned row_bytes_;   // row length in bytes (f48)
    std::vector<std::uint8_t> mem_;
    unsigned next_stamp_;       // address of the next new stamp (C)
    unsigned stamp_count_;      // number of stamps, start $0FC4 (E)
    unsigned index_limit_ = 1;  // next power of two above stamp_count_ (T10)
    unsigned index_bits_ = 0;   // bits of a stamp index (T14)
    unsigned above_;            // chain of the cell above (reg26)
    unsigned left_;             // chain of the cell to the left, word written last (reg12)
    unsigned pos_ = 0;          // byte position of the next cell in the grid (Y)
};

constexpr std::size_t kTileBytes = 128;  // a 16x16 block: four 4bpp tiles

// Uncompressed like $8CCC73: bit 6 = a filler piece in front (byte 1: length in words; with bit 7 a filler word from
// the next two bytes, else zeros), then (info & 0x3F) + 1 data words, without bit 6 (info & 0x7F) + 1 data words
// from byte 1. The rest up to 64 words is the last data word.
std::vector<std::uint8_t> tile_raw(Bytes rom, std::size_t src, std::uint8_t info) {
    std::vector<std::uint8_t> out(kTileBytes, 0);
    std::size_t base = src, header = 0, lead = 0, words = (info & 0x7Fu) + 1u;
    std::uint16_t fill = 0;
    if (info & 0x40) {
        words = (info & 0x3Fu) + 1u;
        const std::uint8_t b1 = read_u8(rom, src + 1);
        header = 1;
        if (b1 & 0x80) {
            lead = b1 & 0x3Fu;
            fill = read_u16(rom, src + 2);
            base += 3;  // this is how the game code computes the data source (base + 3, header 3)
            header = 3;
        } else {
            lead = b1;
        }
    }
    const std::size_t data = base + header + 1;
    std::size_t w = 0;
    auto put = [&](std::uint16_t v) {
        if (w < kTileBytes / 2) {
            out[2 * w] = static_cast<std::uint8_t>(v);
            out[2 * w + 1] = static_cast<std::uint8_t>(v >> 8);
        }
        ++w;
    };
    for (std::size_t i = 0; i < lead; ++i) put(fill);
    std::uint16_t last = fill;
    for (std::size_t i = 0; i < words; ++i) {
        last = read_u16(rom, data + 2 * i);
        put(last);
    }
    while (w < kTileBytes / 2) put(last);
    return out;
}

// A word after mode 0 to 8 or 13 to 15 to out[op]: fixed bytes 0x00/0xFF, bytes from the main stream (data moves
// on) and bytes of the word before.
void tile_mode_word(unsigned mode, Bytes rom, std::size_t& data, std::vector<std::uint8_t>& out, std::size_t op) {
    auto prev = [&](std::size_t i) -> std::uint8_t { return i < 2 ? 0 : out[i - 2]; };
    std::uint8_t lo = 0, hi = 0;
    if (mode < 4) {
        lo = (mode & 1) ? 0xFF : 0x00;
        hi = (mode & 2) ? 0xFF : 0x00;
    } else if (mode < 8) {
        const std::uint8_t b = read_u8(rom, data++);
        const std::uint8_t other = (mode & 1) ? 0xFF : 0x00;
        lo = mode < 6 ? b : other;
        hi = mode < 6 ? other : b;
    } else if (mode == 8) {
        lo = hi = read_u8(rom, data++);
    } else if (mode == 13) {
        lo = prev(op);
        hi = read_u8(rom, data++);
    } else if (mode == 14) {
        lo = read_u8(rom, data++);
        hi = prev(op + 1);
    } else {  // 15
        lo = read_u8(rom, data++);
        hi = static_cast<std::uint8_t>(lo ^ 0xFF);
    }
    out[op] = lo;
    out[op + 1] = hi;
}

// Compressed (bit 7): main stream from src + (info & 0x7F) with indicator bytes (one word per bit, 0 = two bytes raw,
// 1 = mode from the nibble stream from src + 1); modes 9 to 12 repeat the word before 1 to 4 times (12: plus
// another nibble).
std::vector<std::uint8_t> tile_packed(Bytes rom, std::size_t src, std::uint8_t info) {
    std::vector<std::uint8_t> out(kTileBytes, 0);
    std::size_t data = src + (info & 0x7F), cmd = src + 1, op = 0;
    bool second = false;
    auto read4 = [&]() -> unsigned {
        const std::uint8_t v = read_u8(rom, cmd);
        const unsigned r = second ? (v & 0x0F) : (v >> 4);
        if (second) ++cmd;
        second = !second;
        return r;
    };
    while (op < kTileBytes) {
        std::uint8_t ind = read_u8(rom, data++);
        for (int b = 0; b < 8 && op < kTileBytes; ++b, ind = static_cast<std::uint8_t>(ind << 1)) {
            if (!(ind & 0x80)) {
                out[op] = read_u8(rom, data);
                out[op + 1] = read_u8(rom, data + 1);
                data += 2;
                op += 2;
                continue;
            }
            const unsigned mode = read4();
            if (mode >= 9 && mode <= 12) {
                const unsigned n = mode - 8 + (mode == 12 ? read4() : 0);
                for (unsigned k = 0; k < n && op < kTileBytes; ++k) {
                    out[op] = op < 2 ? 0 : out[op - 2];
                    out[op + 1] = op < 2 ? 0 : out[op - 1];
                    op += 2;
                }
                continue;
            }
            tile_mode_word(mode, rom, data, out, op);
            op += 2;
        }
    }
    return out;
}

}  // namespace

std::vector<std::uint8_t> lzss_decompress(Bytes rom, std::size_t src) {
    if (read_u8(rom, src) != 0x03) throw block_error("LZSS block expected (opcode 3)", src);
    const std::size_t size = read_u16(rom, src + 1);
    std::size_t p = src + 3;
    unsigned bitbuf = 0, nbits = 0;
    auto bit = [&]() -> unsigned {
        if (nbits == 0) {
            bitbuf = read_u8(rom, p++);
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
    if (read_u8(rom, src) != 0x07) throw block_error("grid block expected (opcode 7)", src);
    return GridDecoder(rom, src, width, height, fc4).run();
}

std::vector<std::uint8_t> tile_decompress(Bytes rom, std::size_t src) {
    const std::uint8_t info = read_u8(rom, src);
    return (info & 0x80) ? tile_packed(rom, src, info) : tile_raw(rom, src, info);
}

}  // namespace evermore

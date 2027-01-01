#pragma once
// The three compression methods of the maps of Secret of Evermore, ported to C++ from
// secret-of-evermore-re (soe/mapbake.py, soe/lz.py; docs/compression.md). All checked byte-exact against Mesen2
// dumps (map 16: grid, stamps, characters). Inputs are ROM bytes, outputs own data; reading past the
// end of the ROM and broken blocks throw std::runtime_error with the file offset in the text.
#include <cstddef>
#include <cstdint>
#include <vector>

// Bytes (view of the ROM) lies in core/bytes.h; via this header it stays visible for all users of the codecs.
#include "core/bytes.h"

namespace evermore {

// Opcode 3, LZSS ($8C9C5E). src points to the opcode byte 0x03, after it [size:2] and the bit stream.
// 4096-byte ring buffer, control bit 1 = literal, 0 = 16-bit token (position-1 << 4 | length-2), position 0 = end.
std::vector<std::uint8_t> lzss_decompress(Bytes rom, std::size_t src);

// Opcode 7, 2D word codec of the map grid ($8C9EFA). src points to the opcode byte 0x07. Returns w*h
// stamp IDs (byte offsets in the WRAM window from $7F0000: base + 8 * index, base = w * h * 2). fc4 is the
// start value of the counter for new stamps ($0FC4): the number of grass sources from section 4 of the room, else 0
// (r-bin markov.ts; without it the maps with grass drift apart, for example 24 and 56).
std::vector<std::uint16_t> grid_decompress(Bytes rom, std::size_t src, int width, int height, unsigned fc4 = 0);

// 16-mode tile codec of the map graphics: a 16x16 block of 128 bytes (four 4bpp tiles TL, TR, BL, BR).
std::vector<std::uint8_t> tile_decompress(Bytes rom, std::size_t src);

}  // namespace evermore

#pragma once
// Read and write little-endian (ROM, WRAM dumps, VRAM) and convert ROM addresses. The only place for it
// (docs/conventions.md, "No duplicate code").
//
// read_u8/read_u16/read_u24 check the length and throw std::runtime_error with the file offset in the text: they are
// meant for the extraction boundary (broken or too short data). write_u16 does not check; it writes in the game tick
// into own buffers of fixed size, and nothing is thrown there.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include "core/span.h"

namespace evermore {

// View of foreign bytes (ROM, dump). The caller owns them.
using Bytes = evermore::span<const std::uint8_t>;

// Throws if [at, at + n) does not lie entirely in data.
inline void require_bytes(Bytes data, std::size_t at, std::size_t n) {
    if (at <= data.size() && n <= data.size() - at) return;
    char text[96];
    std::snprintf(text, sizeof(text), "read of %zu bytes at offset 0x%06zX past the end (size 0x%06zX)", n, at,
                  data.size());
    throw std::runtime_error(text);
}

inline std::uint8_t read_u8(Bytes b, std::size_t at) {
    require_bytes(b, at, 1);
    return b[at];
}

inline std::uint16_t read_u16(Bytes b, std::size_t at) {
    require_bytes(b, at, 2);
    return static_cast<std::uint16_t>(b[at] | b[at + 1] << 8);
}

// Three bytes, for example a long pointer lo, mid, bank.
inline std::uint32_t read_u24(Bytes b, std::size_t at) {
    require_bytes(b, at, 3);
    return static_cast<std::uint32_t>(b[at] | b[at + 1] << 8 | b[at + 2] << 16);
}

// Unchecked reading in the game tick from buffers of fixed size whose length is checked on entry.
inline std::uint16_t peek_u16(Bytes b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | b[at + 1] << 8);
}
inline std::uint32_t peek_u24(Bytes b, std::size_t at) {
    return static_cast<std::uint32_t>(peek_u16(b, at) | b[at + 2] << 16);
}
inline std::uint32_t peek_u32(Bytes b, std::size_t at) {
    return peek_u24(b, at) | static_cast<std::uint32_t>(b[at + 3]) << 24;
}

// 16-bit calculation like the 65816: result cut off, and the N flag of a CMP (bit 15 of a - b).
constexpr std::uint16_t wrap16(int v) {
    return static_cast<std::uint16_t>(v);
}
constexpr bool negative16(int v) {  // bit 15, like BMI after LDA
    return (v & 0x8000) != 0;
}
constexpr bool cmp_negative(int a, int b) {
    return negative16(wrap16(a - b));
}
constexpr std::uint16_t abs16(std::uint16_t v) {  // BPL; DEC; EOR #$FFFF
    return negative16(v) ? wrap16(-v) : v;
}

inline void write_u16(evermore::span<std::uint8_t> b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<std::uint8_t>(v);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
}

inline void write_u24(evermore::span<std::uint8_t> b, std::size_t at, std::uint32_t v) {
    write_u16(b, at, static_cast<std::uint16_t>(v));
    b[at + 2] = static_cast<std::uint8_t>(v >> 16);
}
inline void write_u32(evermore::span<std::uint8_t> b, std::size_t at, std::uint32_t v) {
    write_u16(b, at, static_cast<std::uint16_t>(v));
    write_u16(b, at + 2, static_cast<std::uint16_t>(v >> 16));
}

// HiROM: bank $C0-$FF (mirrored from $40 and $80) with 64 KiB per bank, file offset = address without the upper two
// bank bits. Example $E0:FDE4 -> 0x20FDE4.
constexpr std::size_t hirom_to_file(std::uint32_t snes) {
    return snes & 0x3FFFFFu;
}

// Word at a SNES address of the ROM, unchecked like peek_u16. Own name: text/rom_read.h has rom_u16 with file offset
// (size_t), and on x86 size_t and uint32_t are the same type.
inline std::uint16_t rom_snes_u16(Bytes rom, std::uint32_t snes) {
    return peek_u16(rom, hirom_to_file(snes));
}

// Reverse for addresses that the game keeps in its state (for example trigger lists): SNES address in the FastROM
// mirror from $80:0000, valid for file offsets below 4 MiB.
constexpr std::uint32_t file_to_hirom_fast(std::size_t file) {
    return static_cast<std::uint32_t>(0x800000u + file);
}

}  // namespace evermore

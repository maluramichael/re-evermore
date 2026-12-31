#pragma once
// Checked reads from the headerless Europe ROM, only during extraction (text, fonts, menus). HiROM: the
// File offset of a SNES address is address & 0x3FFFFF. Throws std::runtime_error with the offset in the message.
// TODO: move to core/bytes.h once checked readers are available there (cleanup agent, round 3).
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

#include "codec/codecs.h"

namespace evermore {

constexpr std::size_t rom_offset(std::uint32_t snes) {
    return snes & 0x3FFFFF;
}

[[noreturn]] inline void rom_read_failed(std::size_t off) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "ROM: Lesen bei 0x%06zX hinter dem Ende", off);
    throw std::runtime_error(buf);
}

inline std::uint8_t rom_u8(Bytes rom, std::size_t off) {
    if (off >= rom.size()) rom_read_failed(off);
    return rom[off];
}

inline std::uint16_t rom_u16(Bytes rom, std::size_t off) {
    return static_cast<std::uint16_t>(rom_u8(rom, off) | rom_u8(rom, off + 1) << 8);
}

inline std::vector<std::uint8_t> rom_bytes(Bytes rom, std::size_t off, std::size_t n) {
    if (off + n > rom.size()) rom_read_failed(off + n);
    return std::vector<std::uint8_t>(rom.begin() + static_cast<std::ptrdiff_t>(off),
                                     rom.begin() + static_cast<std::ptrdiff_t>(off + n));
}

// Null-terminated string; with_zero: include the 0 (the renderer expects text this way).
inline std::vector<std::uint8_t> rom_cstr(Bytes rom, std::size_t off, bool with_zero = false) {
    std::vector<std::uint8_t> out;
    for (std::size_t o = off; rom_u8(rom, o) != 0; ++o) out.push_back(rom[o]);
    if (with_zero) out.push_back(0);
    return out;
}

}  // namespace evermore

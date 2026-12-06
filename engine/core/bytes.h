#pragma once
// Little-endian lesen und schreiben (ROM, WRAM-Abzüge, VRAM). Ohne Prüfung: die Aufrufer prüfen die Größe an der
// Extraktionsgrenze.
#include <cstddef>
#include <cstdint>
#include <span>

namespace evermore {

inline std::uint16_t read_u16(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | b[at + 1] << 8);
}

inline void write_u16(std::span<std::uint8_t> b, std::size_t at, std::uint16_t v) {
    b[at] = static_cast<std::uint8_t>(v);
    b[at + 1] = static_cast<std::uint8_t>(v >> 8);
}

}  // namespace evermore

#pragma once
// Little-endian lesen und schreiben (ROM, WRAM-Abzüge, VRAM) und ROM-Adressen umrechnen. Die einzige Stelle dafür
// (docs/conventions.md, "Kein doppelter Code").
//
// read_u8/read_u16/read_u24 prüfen die Länge und werfen std::runtime_error mit dem Dateioffset im Text: sie sind für
// die Extraktionsgrenze gedacht (kaputte oder zu kurze Daten). write_u16 prüft nicht; es schreibt im Spiel-Takt in
// eigene Puffer fester Größe, und dort wird nicht geworfen.
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include "core/span.h"

namespace evermore {

// Sicht auf fremde Bytes (ROM, Abzug). Besitz liegt beim Aufrufer.
using Bytes = evermore::span<const std::uint8_t>;

// Wirft, wenn [at, at + n) nicht ganz in data liegt.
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

// Drei Byte, z. B. ein Langzeiger lo, mid, bank.
inline std::uint32_t read_u24(Bytes b, std::size_t at) {
    require_bytes(b, at, 3);
    return static_cast<std::uint32_t>(b[at] | b[at + 1] << 8 | b[at + 2] << 16);
}

// Ungeprüftes Lesen im Spiel-Takt aus Puffern fester Größe, deren Länge beim Einstieg geprüft ist.
inline std::uint16_t peek_u16(Bytes b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | b[at + 1] << 8);
}
inline std::uint32_t peek_u24(Bytes b, std::size_t at) {
    return static_cast<std::uint32_t>(peek_u16(b, at) | b[at + 2] << 16);
}
inline std::uint32_t peek_u32(Bytes b, std::size_t at) {
    return peek_u24(b, at) | static_cast<std::uint32_t>(b[at + 3]) << 24;
}

// 16-Bit-Rechnung wie der 65816: Ergebnis abgeschnitten, und das N-Flag eines CMP (Bit 15 von a - b).
constexpr std::uint16_t wrap16(int v) {
    return static_cast<std::uint16_t>(v);
}
constexpr bool negative16(int v) {  // Bit 15, wie BMI nach LDA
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

// HiROM: Bank $C0-$FF (gespiegelt ab $40 und $80) mit 64 KiB je Bank, Dateioffset = Adresse ohne die oberen zwei
// Bankbits. Beispiel $E0:FDE4 -> 0x20FDE4.
constexpr std::size_t hirom_to_file(std::uint32_t snes) {
    return snes & 0x3FFFFFu;
}

// Wort an einer SNES-Adresse der ROM, ungeprüft wie peek_u16. Eigener Name: text/rom_read.h hat rom_u16 mit Dateioffset
// (size_t), und auf x86 sind size_t und uint32_t derselbe Typ.
inline std::uint16_t rom_snes_u16(Bytes rom, std::uint32_t snes) {
    return peek_u16(rom, hirom_to_file(snes));
}

// Umkehrung für Adressen, die das Spiel in seinem Zustand führt (z. B. Auslöserlisten): SNES-Adresse im FastROM-Spiegel
// ab $80:0000, gültig für Dateioffsets unter 4 MiB.
constexpr std::uint32_t file_to_hirom_fast(std::size_t file) {
    return static_cast<std::uint32_t>(0x800000u + file);
}

}  // namespace evermore

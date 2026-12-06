#include "sprite/sprite_rom.h"

#include <cstdio>
#include <stdexcept>
#include <string>

namespace evermore {
namespace {

constexpr std::uint32_t kSmallBlockTable = 0xD90000;  // 3 Byte je Block, Index = Block * 3
constexpr std::uint32_t kLargeBlockTable = 0xEE0000;
constexpr std::uint8_t kSmallBankBase = 0xD2;  // Bank = Basis + (Byte 2 & $7F) ($80A504 / $80A7F9)
constexpr std::uint8_t kLargeBankBase = 0xDA;  // ($80974A / $80A2DF)
constexpr std::uint32_t kPaletteBank = 0x900000;
constexpr std::uint32_t kLargeNameTable = 0x809478, kLargeTile = 0x8094D8, kLargeVramWord = 0x809538;

std::string hex24(std::uint32_t a) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "$%06X", static_cast<unsigned>(a & 0xFFFFFF));
    return buf;
}

// Block-Nullwortcodec (docs/compression.md, Lader $80A517 ff.): je 8 Wörter ein Statusbyte, gesetztes Bit = Wort
// $0000, gelöschtes Bit = Wort aus dem Strom.
template <std::size_t N>
std::array<std::uint8_t, N> decode_block(std::span<const std::uint8_t> rom, std::uint32_t src, bool compressed) {
    std::array<std::uint8_t, N> out{};
    if (!compressed) {
        for (std::size_t i = 0; i < N; ++i) out[i] = rom_byte(rom, src + static_cast<std::uint32_t>(i));
        return out;
    }
    std::size_t dst = 0;
    for (std::size_t group = 0; group < N / 16; ++group) {
        std::uint8_t bits = rom_byte(rom, src++);
        for (int k = 0; k < 8; ++k, bits >>= 1, dst += 2) {
            if (bits & 1) continue;
            out[dst] = rom_byte(rom, src++);
            out[dst + 1] = rom_byte(rom, src++);
        }
    }
    return out;
}

template <std::size_t N>
std::array<std::uint8_t, N> read_block(std::span<const std::uint8_t> rom, std::uint32_t table, std::uint8_t bank_base,
                                       std::uint16_t block) {
    const std::uint32_t entry = table + 3u * block;
    const std::uint16_t offset = rom_word(rom, entry);
    const std::uint8_t hi = rom_byte(rom, entry + 2);
    const std::uint32_t bank = static_cast<std::uint8_t>(bank_base + (hi & 0x7F));
    return decode_block<N>(rom, bank << 16 | offset, (hi & 0x80) != 0);
}

}  // namespace

std::uint8_t rom_byte(std::span<const std::uint8_t> rom, std::uint32_t snes) {
    const std::size_t at = snes & 0x3FFFFF;
    if (at >= rom.size()) throw std::runtime_error("Figurendaten außerhalb der ROM: " + hex24(snes));
    return rom[at];
}

std::uint16_t rom_word(std::span<const std::uint8_t> rom, std::uint32_t snes) {
    const std::uint32_t bank = snes & 0xFF0000;
    return static_cast<std::uint16_t>(rom_byte(rom, snes) | rom_byte(rom, bank | ((snes + 1) & 0xFFFF)) << 8);
}

SmallBlock read_small_block(std::span<const std::uint8_t> rom, std::uint16_t block) {
    return read_block<32>(rom, kSmallBlockTable, kSmallBankBase, block);
}

LargeBlock read_large_block(std::span<const std::uint8_t> rom, std::uint16_t block) {
    return read_block<128>(rom, kLargeBlockTable, kLargeBankBase, block);
}

std::array<std::uint16_t, 15> read_obj_palette(std::span<const std::uint8_t> rom, std::uint16_t ptr) {
    std::array<std::uint16_t, 15> c{};
    for (std::size_t i = 0; i < c.size(); ++i)
        c[i] = rom_word(rom, kPaletteBank | static_cast<std::uint16_t>(ptr + 2 + 2 * i)) & 0x7FFF;  // CGRAM hat 15 Bit
    return c;
}

LargeSlotTables read_large_slot_tables(std::span<const std::uint8_t> rom) {
    LargeSlotTables t;
    for (std::uint32_t s = 0; s < 96; ++s) {
        t.name_table[s] = rom_byte(rom, kLargeNameTable + s);
        t.tile[s] = rom_byte(rom, kLargeTile + s);
        t.vram_word[s] = rom_word(rom, kLargeVramWord + 2 * s);
    }
    return t;
}

}  // namespace evermore

#include "sprite/sprite_rom.h"

#include <stdexcept>

#include "core/bytes.h"

namespace evermore {
namespace {

constexpr std::uint32_t kSmallBlockTable = 0xD90000;  // 3 bytes per block, index = block * 3
constexpr std::uint32_t kLargeBlockTable = 0xEE0000;
constexpr std::uint8_t kSmallBankBase = 0xD2;  // bank = base + (byte 2 & $7F) ($80A504 / $80A7F9)
constexpr std::uint8_t kLargeBankBase = 0xDA;  // ($80974A / $80A2DF)
constexpr std::uint32_t kPaletteBank = 0x900000;
constexpr std::uint32_t kLargeNameTable = 0x809478, kLargeTile = 0x8094D8, kLargeVramWord = 0x809538;

// Block zero-word codec (docs/compression.md, loader at $80A517 onward): one status byte per 8 words.
// A set bit means word $0000. A cleared bit reads a word from the stream.
template <std::size_t N>
std::array<std::uint8_t, N> decode_block(const SpriteRom& rom, std::uint32_t src, bool compressed) {
    std::array<std::uint8_t, N> out{};
    if (!compressed) {
        for (std::size_t i = 0; i < N; ++i) out[i] = rom.byte(src + static_cast<std::uint32_t>(i));
        return out;
    }
    std::size_t dst = 0;
    for (std::size_t group = 0; group < N / 16; ++group) {
        std::uint8_t bits = rom.byte(src++);
        for (int k = 0; k < 8; ++k, bits >>= 1, dst += 2) {
            if (bits & 1) continue;
            out[dst] = rom.byte(src++);
            out[dst + 1] = rom.byte(src++);
        }
    }
    return out;
}

template <std::size_t N>
std::array<std::uint8_t, N> read_block(const SpriteRom& rom, std::uint32_t table, std::uint8_t bank_base,
                                       std::uint16_t block) {
    const std::uint32_t entry = table + 3u * block;
    const std::uint16_t offset = rom.word(entry);
    const std::uint8_t hi = rom.byte(entry + 2);
    const std::uint32_t bank = static_cast<std::uint8_t>(bank_base + (hi & 0x7F));
    return decode_block<N>(rom, bank << 16 | offset, (hi & 0x80) != 0);
}

}  // namespace

std::uint8_t SpriteRom::byte(std::uint32_t snes) const {
    const std::size_t at = hirom_to_file(snes);
    if (at >= rom_.size()) {
        ++misses_;
        return 0;
    }
    return rom_[at];
}

std::uint16_t SpriteRom::word(std::uint32_t snes) const {
    const std::uint32_t bank = snes & 0xFF0000;
    return static_cast<std::uint16_t>(byte(snes) | byte(bank | ((snes + 1) & 0xFFFF)) << 8);
}

SmallBlock SpriteRom::small_block(std::uint16_t block) const {
    return read_block<32>(*this, kSmallBlockTable, kSmallBankBase, block);
}

LargeBlock SpriteRom::large_block(std::uint16_t block) const {
    return read_block<128>(*this, kLargeBlockTable, kLargeBankBase, block);
}

std::array<std::uint16_t, 15> SpriteRom::obj_palette(std::uint16_t ptr) const {
    std::array<std::uint16_t, 15> c{};
    for (std::size_t i = 0; i < c.size(); ++i)
        c[i] = word(kPaletteBank | static_cast<std::uint16_t>(ptr + 2 + 2 * i)) & 0x7FFF;
    return c;
}

LargeSlotTables read_large_slot_tables(evermore::span<const std::uint8_t> rom) {
    const SpriteRom r(rom);
    LargeSlotTables t;
    for (std::uint32_t s = 0; s < LargeSlotTables::kEntries; ++s) {
        t.name_table[s] = r.byte(kLargeNameTable + s);
        t.tile[s] = r.byte(kLargeTile + s);
        t.vram_word[s] = r.word(kLargeVramWord + 2 * s);
    }
    if (r.misses() != 0) throw std::runtime_error("ROM ohne Platztabellen der 16x16-Sprites ($80:9478-$80:95F7)");
    return t;
}

std::uint16_t facing_entry(const SpriteRom& rom, std::uint16_t entry, std::uint16_t facing) {
    const std::uint16_t flags = rom.word(kActionTable + entry + 2u);
    if (flags & kActionEightWay) return wrap16(entry + 2 * facing);
    if (flags & kActionFourWay) return wrap16(entry + rom.word(kFourWayFacing + (facing & 0x0E)));
    return entry;
}

std::uint32_t action_script(const SpriteRom& rom, std::uint16_t entry) {
    return rom.word(kActionTable + entry) | static_cast<std::uint32_t>(rom.byte(kActionTable + entry + 2u)) << 16;
}

}  // namespace evermore

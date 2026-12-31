#pragma once
// Actor graphics data from the ROM (Europe, HiROM): metasprites, graphics blocks, and OBJ palettes. Formats follow
// secret-of-evermore-re docs/sprites.md and docs/oam.md, checked against the oracle (tests/test_sprite.cpp).
//
// Metasprite (24-bit pointer, read by sprite_compose at $809032): count, dataoff, and for count >= 3, a bounds
// rectangle (signed left and top, width, height). Starting at dataoff there are count chunks of 5 bytes each, {flags,
// x, y, block}. Bit 0 of flags selects a 16x16 block (table $EE0000) instead of 8x8 ($D90000).
#include <array>
#include <cstddef>
#include <cstdint>
#include "core/span.h"

namespace evermore {

// ROM metasprites shared by several scenes: the boy's image (load prompt, Action page, pointer $145F when equipping
// a weapon in scene/party) and the B button labeled "SELECT" (save menu, Action page).
constexpr std::uint32_t kBoyMetasprite = 0xCB0165, kSelectButtonSprite = 0xCD4152, kPointerSprite = 0xCD3CBE;

// Block graphics: 8x8 (32 bytes, one 4bpp tile) or 16x16 (128 bytes, four tiles in upper-left, upper-right,
// lower-left, lower-right order), as loaders $80A4B4 and $8096FD write them to the buffer.
using SmallBlock = std::array<std::uint8_t, 32>;
using LargeBlock = std::array<std::uint8_t, 128>;

// Data view for bytecode and large tables (docs/conventions.md "Data at run time"). This class owns the source choice:
// the checked ROM image today, a separate data file in M1b.
// Game-tick reads never throw. They use SNES addresses (banks $C0-$FF and their mirrors). Reads outside the ROM
// return 0 and increment misses() for bad pointers. The tests require zero misses.
class SpriteRom {
public:
    explicit SpriteRom(evermore::span<const std::uint8_t> rom) : rom_(rom) {}
    std::uint8_t byte(std::uint32_t snes) const;
    std::uint16_t word(std::uint32_t snes) const;  // second byte in the same bank
    SmallBlock small_block(std::uint16_t block) const;
    LargeBlock large_block(std::uint16_t block) const;
    // OBJ palette at $90:ptr: colors 1 to 15 (loader $90CF5D skips color 0), 15 bits as in CGRAM.
    std::array<std::uint16_t, 15> obj_palette(std::uint16_t ptr) const;
    int misses() const { return misses_; }

private:
    evermore::span<const std::uint8_t> rom_;
    mutable int misses_ = 0;
};

// Action table ($908124): 4 bytes per entry (pointer, bank, flags). In the word at +2, bit 15 means eight direction
// variants in a row and bit 14 means four.
inline constexpr std::uint32_t kActionTable = 0xC40000;
inline constexpr std::uint16_t kActionEightWay = 0x8000, kActionFourWay = 0x4000;
// $90815B: maps facing (0, 2 through 14) to one of four values (0, 4, 8, 12), also the action table offset.
inline constexpr std::uint32_t kFourWayFacing = 0x90815B;
// Entry for the facing direction ($908124, $90819A).
std::uint16_t facing_entry(const SpriteRom& rom, std::uint16_t entry, std::uint16_t facing);
// The entry's 24-bit script pointer as stored ($908139).
std::uint32_t action_script(const SpriteRom& rom, std::uint16_t entry);

// 16x16 slot tables in bank $80: attribute byte bit 0 (second name table), tile number, and VRAM
// word address per slot ($809478, $8094D8, $809538). Valid slots are 0 to $5F. The slot comes from an
// 8-bit register and leftover WRAM, so all 256 entries are included, even the ROM bytes after the tables
// that the original would read.
struct LargeSlotTables {
    static constexpr std::size_t kEntries = 256;
    std::array<std::uint8_t, kEntries> name_table{};
    std::array<std::uint8_t, kEntries> tile{};
    std::array<std::uint16_t, kEntries> vram_word{};
};
// Throws std::runtime_error at extraction if the ROM lacks these tables.
LargeSlotTables read_large_slot_tables(evermore::span<const std::uint8_t> rom);

}  // namespace evermore

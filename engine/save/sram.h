#pragma once
// Save games: the 8 KiB battery RAM ($30:6000-$30:7FFF) of the Europe ROM, the same as the .srm file of emulators.
// Derivation from the game code (secret-of-evermore-re docs/save.md, soe/save.py):
//   $306000   sound option 0/1: Select in the options menu toggles ($8D9E5C), goes as command $16 with Y from
//             $C5:0008 to the sound driver ($808C2E); if no slot is valid, the start sets 1 ($808B87)
//   $306001   last used slot * 2 (load $8DCB9E, save $8DD125, read at start $808B6C)
//   slots     four, starts from the table $C5:0000: $6002, $6333, $6664, $6995, 0x331 bytes each
//   slot      +0 checksum (u16), +2 815 bytes of data; written by $8DAF89, read by $8DB2B1
//   valid     checksum is right ($8DC663 checks all four, bit n per valid slot); an empty slot (all
//             zeros) has the sum $C5BF, so it is invalid
//
// The data of a slot stays a byte block here: what is in which field is listed in soe/save.py FIELDS (source
// in WRAM per field, checked against a save written by the game). Only the three strings are named.
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"

namespace evermore {

constexpr std::size_t kSramSize = 0x2000;
constexpr int kSaveSlots = 4;
constexpr std::size_t kSlotSize = 0x331;
constexpr std::size_t kSlotData = 0x32F;  // bytes behind the checksum (LDY #$032F at $8DB220 and $8DC677)
constexpr std::array<std::size_t, kSaveSlots> kSlotOffset = {0x0002, 0x0333, 0x0664, 0x0995};

// $8DB22F: A = $16FF; per byte a 16-bit ASL (not before the first), then an 8-bit ADC with the carry of the ASL.
std::uint16_t save_checksum(Bytes data);

struct SavedPosition {
    std::uint16_t x = 0, y = 0;
};
using SavedPartyPosition = std::array<SavedPosition, 2>;

struct SaveSlot {
    std::array<std::uint8_t, kSlotData> data{};
    std::optional<SavedPartyPosition> position;

    // Strings in the slot (offsets from the slot start 0x002, 0x026, 0x04A, 0x24 bytes of room each). They are copied
    // with $80B148 up to and including the 0, behind it what was there before stays.
    std::vector<std::uint8_t> location() const { return text(0x002); }  // place, passed in by the save menu
    std::vector<std::uint8_t> boy() const { return text(0x026); }       // $7E:2210
    std::vector<std::uint8_t> dog() const { return text(0x04A); }       // $7E:2234
    // Numbers in the slot, offset from the slot start as in docs/save.md (little endian).
    std::uint32_t u8(std::size_t slot_offset) const { return data[slot_offset - 2]; }
    std::uint32_t u16(std::size_t slot_offset) const { return u8(slot_offset) | u8(slot_offset + 1) << 8; }
    std::uint32_t u24(std::size_t slot_offset) const { return u16(slot_offset) | u8(slot_offset + 2) << 16; }
    // Throws if the text with its 0 does not fit into the 0x24 bytes.
    void set_location(const std::vector<std::uint8_t>& s) { set_text(0x002, s); }
    void set_boy(const std::vector<std::uint8_t>& s) { set_text(0x026, s); }
    void set_dog(const std::vector<std::uint8_t>& s) { set_text(0x04A, s); }

private:
    std::vector<std::uint8_t> text(std::size_t slot_offset) const;
    void set_text(std::size_t slot_offset, const std::vector<std::uint8_t>& s);
};

struct Sram {
    std::array<std::uint8_t, kSramSize> bytes{};

    std::uint8_t sound_option() const { return bytes[0]; }
    void set_sound_option(std::uint8_t v) { bytes[0] = v; }
    int last_slot() const { return (bytes[1] & 7) >> 1; }  // like $808B6C: AND #7, as index /2
    void set_last_slot(int k) { bytes[1] = static_cast<std::uint8_t>(k * 2); }

    std::uint16_t stored_checksum(int k) const;
    bool slot_valid(int k) const;
    SaveSlot slot(int k) const;
    // Writes the data and the checksum like $8DAF89 (data) and $8DB21E-$8DB229 (sum).
    void put_slot(int k, const SaveSlot& s);
};

// $8DAF89: fill the slot from work memory (field list like soe/save.py FIELDS). location: place with 0. What
// stood behind the 0 in the three texts stays.
void capture_slot(SaveSlot& slot, Bytes wram, const std::vector<std::uint8_t>& location);
// The save back into the game state (WRAM, 128 KiB), like loading: fields and names, not the place.
void restore_slot(const SaveSlot& slot, evermore::span<std::uint8_t> wram);

// Read and write the .srm file (exactly 8 KiB). load_sram throws if the file is missing or has another size.
Sram load_sram(const std::filesystem::path& path);
void save_sram(const std::filesystem::path& path, const Sram& sram);

}  // namespace evermore

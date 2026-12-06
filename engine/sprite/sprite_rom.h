#pragma once
// Daten der Figurengrafik aus der ROM (Europa, HiROM): Metasprites, Grafikblöcke und OBJ-Paletten. Formate nach
// secret-of-evermore-re docs/sprites.md und docs/oam.md, am Orakel geprüft (tests/test_sprite.cpp).
//
// Metasprite (Zeiger 24 Bit, gelesen von sprite_compose $809032): count, dataoff, bei count >= 3 ein Rahmen
// (links, oben vorzeichenbehaftet, Breite, Höhe) für die Vorabprüfung, ab dataoff count Stücke zu 5 Byte
// {flags, x, y, block}. flags Bit 0: 16x16-Block (Tabelle $EE0000) statt 8x8 ($D90000).
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace evermore {

// ROM-Byte an einer SNES-Adresse (Bänke $C0-$FF und ihre Spiegel). Lesen außerhalb der ROM wirft
// std::runtime_error mit der Adresse.
std::uint8_t rom_byte(std::span<const std::uint8_t> rom, std::uint32_t snes);
std::uint16_t rom_word(std::span<const std::uint8_t> rom, std::uint32_t snes);

// Grafik eines Blocks: 8x8 (32 Byte, eine 4bpp-Kachel) oder 16x16 (128 Byte, vier Kacheln oben links, oben
// rechts, unten links, unten rechts), wie der Lader $80A4B4 bzw. $8096FD sie in den Puffer schreibt.
using SmallBlock = std::array<std::uint8_t, 32>;
using LargeBlock = std::array<std::uint8_t, 128>;
SmallBlock read_small_block(std::span<const std::uint8_t> rom, std::uint16_t block);
LargeBlock read_large_block(std::span<const std::uint8_t> rom, std::uint16_t block);

// OBJ-Palette ab $90:ptr: Farben 1 bis 15 (Farbe 0 schreibt der Lader $90CF5D nicht).
std::array<std::uint16_t, 15> read_obj_palette(std::span<const std::uint8_t> rom, std::uint16_t ptr);

// Tabellen der 16x16-Plätze in Bank $80: Bit 0 des Attributbytes (zweite Namenstabelle), Kachelnummer und
// VRAM-Wortadresse je Platz ($809478, $8094D8, $809538).
struct LargeSlotTables {
    std::array<std::uint8_t, 96> name_table{};
    std::array<std::uint8_t, 96> tile{};
    std::array<std::uint16_t, 96> vram_word{};
};
LargeSlotTables read_large_slot_tables(std::span<const std::uint8_t> rom);

}  // namespace evermore

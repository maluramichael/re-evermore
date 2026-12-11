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
#include "core/span.h"

namespace evermore {

// Metasprites in der ROM, die mehrere Szenen brauchen: das Bild des Jungen (Ladefrage, Seite Action; als Zeiger $145F
// beim Anlegen der Waffe, scene/party) und die Taste B mit "SELECT" (Speichermenü, Seite Action).
constexpr std::uint32_t kBoyMetasprite = 0xCB0165, kSelectButtonSprite = 0xCD4152, kPointerSprite = 0xCD3CBE;

// Grafik eines Blocks: 8x8 (32 Byte, eine 4bpp-Kachel) oder 16x16 (128 Byte, vier Kacheln oben links, oben
// rechts, unten links, unten rechts), wie der Lader $80A4B4 bzw. $8096FD sie in den Puffer schreibt.
using SmallBlock = std::array<std::uint8_t, 32>;
using LargeBlock = std::array<std::uint8_t, 128>;

// Datensicht für Bytecode und große Tabellen (docs/conventions.md "Daten zur Laufzeit"): heute das geprüfte
// ROM-Abbild, später die eigene Datendatei (M1b); nur diese Klasse weiß, woher die Bytes kommen.
// Lesen im Spiel-Takt ohne Ausnahmen: SNES-Adressen (Bänke $C0-$FF und ihre Spiegel), außerhalb der
// ROM liest es 0 und zählt das in misses() (kaputter Zeiger; die Tests verlangen 0).
class SpriteRom {
public:
    explicit SpriteRom(evermore::span<const std::uint8_t> rom) : rom_(rom) {}
    std::uint8_t byte(std::uint32_t snes) const;
    std::uint16_t word(std::uint32_t snes) const;  // zweites Byte in derselben Bank
    SmallBlock small_block(std::uint16_t block) const;
    LargeBlock large_block(std::uint16_t block) const;
    // OBJ-Palette ab $90:ptr: Farben 1 bis 15 (Farbe 0 schreibt der Lader $90CF5D nicht), 15 Bit wie im CGRAM.
    std::array<std::uint16_t, 15> obj_palette(std::uint16_t ptr) const;
    int misses() const { return misses_; }

private:
    evermore::span<const std::uint8_t> rom_;
    mutable int misses_ = 0;
};

// Aktionstabelle ($908124): 4 Byte je Eintrag (Zeiger, Bank, Kennbits). Kennbits im Wort ab +2: Bit 15 acht, Bit 14
// vier Richtungsvarianten hintereinander.
inline constexpr std::uint32_t kActionTable = 0xC40000;
inline constexpr std::uint16_t kActionEightWay = 0x8000, kActionFourWay = 0x4000;
// $90815B: Blickrichtung (0, 2 bis 14) auf eine von vier (0, 4, 8, 12), zugleich der Versatz in der Aktionstabelle.
inline constexpr std::uint32_t kFourWayFacing = 0x90815B;
// Eintrag zur Blickrichtung ($908124, $90819A).
std::uint16_t facing_entry(const SpriteRom& rom, std::uint16_t entry, std::uint16_t facing);
// Skript (24 Bit) des Eintrags, wie er steht ($908139).
std::uint32_t action_script(const SpriteRom& rom, std::uint16_t entry);

// Tabellen der 16x16-Plätze in Bank $80: Bit 0 des Attributbytes (zweite Namenstabelle), Kachelnummer und
// VRAM-Wortadresse je Platz ($809478, $8094D8, $809538). Gültig sind die Plätze 0 bis $5F; der Platz kommt aber aus
// einem 8-Bit-Register und aus WRAM-Resten, deshalb stehen alle 256 Einträge da, dahinter liegende ROM-Bytes
// eingeschlossen, wie das Original sie lesen würde.
struct LargeSlotTables {
    static constexpr std::size_t kEntries = 256;
    std::array<std::uint8_t, kEntries> name_table{};
    std::array<std::uint8_t, kEntries> tile{};
    std::array<std::uint16_t, kEntries> vram_word{};
};
// An der Extraktionsgrenze: wirft std::runtime_error, wenn die ROM die Tabellen nicht enthält.
LargeSlotTables read_large_slot_tables(evermore::span<const std::uint8_t> rom);

}  // namespace evermore

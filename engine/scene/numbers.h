#pragma once
// Zahlen über den Figuren: Schaden und "daneben". Zustand im WRAM-Abbild wie im Original: vier Plätze zu $1B Byte ab
// $7E0ECA, vergeben im Ring ($0F36), dazu die Farbe der Ziffern ($0F52-$0F5A, OBJ-Farbe 190). Angelegt beim Treffer
// ($90D87B), je Durchlauf der Hauptschleife von einem kleinen Skriptläufer bewegt und gezeichnet ($90D800).
//
// Platz: +$00 Restbilder des Schritts, +$02 Skriptzeiger in Bank $90 (0 = frei), +$04 Zielfigur, +$06 Zahl der
// Ziffern, +$07 Abstand der Ziffern, +$08 Höhe je Ziffer, +$0D Steigen je Ziffer, +$12 Bild je Ziffer, +$17 Wert,
// +$19 Farbe (BGR555, zugleich die Art).
#include <cstdint>
#include <optional>
#include <vector>
#include "core/span.h"

#include "sprite/sprite_rom.h"
#include "sprite/sprite_snes.h"

namespace evermore {

inline constexpr std::uint16_t kMissNumber = 0xFFFF;   // "daneben" statt einer Zahl
inline constexpr std::uint16_t kDamageColor = 0x017F;  // Farbe des Schadens
inline constexpr int kNumberColorIndex = 190;          // CGRAM

// $90D87B: eine Zahl über der Figur target. Läuft dort noch eine derselben Farbe und ist sie jung, wird addiert.
void show_number(evermore::span<std::uint8_t> wram, std::uint16_t value, std::uint16_t color, std::uint16_t target);

// $90D800: jeder belegte Platz einen Durchlauf; die Ziffern kommen als direkte Zeichenaufträge ($809032) an draws.
// Gibt die neue Farbe der Ziffern, wenn sie sich ändert (CGRAM kNumberColorIndex).
std::optional<std::uint16_t> tick_numbers(evermore::span<std::uint8_t> wram, const SpriteRom& rom,
                                          std::vector<SpriteDraw>& draws);

// $90D2C9: Farbe from um amount/256 auf to zu, je Anteil abgeschnitten in Richtung from (amount $100: to).
std::uint16_t mix_number_color(std::uint16_t from, std::uint16_t to, std::uint16_t amount);

}  // namespace evermore

#pragma once
// HUD der Gruppe unten im Bild: je ein Kasten für Junge und Hund auf BG3 ($8F86E6, $8F8979, $8F87D4). Der Zustand steht
// wie im Original im Spielzustand: $0B29 (Bit 0 an, Bit 1 gezeichnet, Bit 2 Kasten des Jungen aus, Bit 3 Kasten des
// Hundes aus), Spalte und Zeile je Kasten ($051D/$051F Junge, $0561/$0563 Hund), ausgeblendete Figuren in $2261 (Bit 1
// Junge, Bit 0 Hund; fehlt eine, steht der Kasten der anderen in der Mitte). Zeichnen ist Sache der SNES-Ausgabe
// (hud_box in scene/field_snes.h).
#include <cstdint>
#include <optional>
#include "core/span.h"

#include "scene/field.h"

namespace evermore {

// Feste Lage der Kästen aus $8F8728-$8F87CD (Teil von $8F86E6, im Original beim Laden der Titelkarte): Junge Spalte
// 3, Hund Spalte 19, beide Zeile 25. Die Kachelwörter der Kästen dort ($0521-$0533, $0545-$0551 und beim Hund) braucht
// die Ausgabe nicht, sie zeichnet aus der Vorlage $CF8000.
void init_hud_boxes(evermore::span<std::uint8_t> wram);

// Was ein Durchlauf von $8F8979 an der BG3-Fläche tut: nichts, die Zeilen 24-27 leeren ($8F8A20, HUD aus) oder leeren
// und die Kästen neu zeichnen ($8F87D4, HUD an und noch nicht gezeichnet).
enum class HudDraw : std::uint8_t { None, Clear, Draw };

// $8F8979: Bits 1-3 von $0B29 und die Spalten nach $2261, dann was zu zeichnen ist.
HudDraw hud_pass(evermore::span<std::uint8_t> wram);

// Kasten einer Figur (Junge oder Hund, nach Lage der Figur im Speicher) mit Spalte, Zeile und Lebenspunkten; on, wenn
// das HUD an ist, die Figur existiert und ihr Kasten nicht aus ist.
Field::Hud boy_hud(evermore::span<const std::uint8_t> wram);
Field::Hud dog_hud(evermore::span<const std::uint8_t> wram);

// Neuaufbau nach einem Bildschirm, der die BG3-Fläche gelöscht hat: $8F86E6 stellt die Kästen an ihren Platz und
// schaltet das HUD an ($0B29 = 1), nach dem Zeichnen setzt $8F87D4 "gezeichnet".
void reset_hud(evermore::span<std::uint8_t> wram);
void mark_hud_drawn(evermore::span<std::uint8_t> wram);
// Nur "gezeichnet" zurück ($9092B1, Kartenlader): der nächste hud_pass baut die Kästen neu auf.
void forget_hud(evermore::span<std::uint8_t> wram);

// Kasten, wie $8F87D4 ihn beim Neuaufbau zeichnet (box 0 Junge, 1 Hund): on, wenn die Figur existiert, nicht
// ausgeblendet ($2261) und ihr Kasten nicht aus ist. Ob das HUD an ist ($0B29 Bit 0), fragt die Routine nicht.
Field::Hud rebuilt_hud_box(evermore::span<const std::uint8_t> wram, int box);

// Ladezeile unter den HP ($8F8ABA): Prozent der Ladung, oder voll durchgezogen.
struct ChargeRow {
    bool solid = false;
    int percent = 0;
};

// Ein Durchlauf der Ladezeile von Junge oder Hund (figure: Figurenblock), nur bei sichtbarem Kasten. Ist die Ladung
// voll, steht erst 15 Durchläufe lang "100%" (Zähler $0B4D bzw. $0B4F), dann der durchgezogene Balken. Leer: die Zeile
// bleibt, wie sie steht (auch bei Ladungen über $400, die der erste Kampf nicht erreicht).
std::optional<ChargeRow> charge_row(evermore::span<std::uint8_t> wram, std::uint16_t figure);

// One pass of the warning at low HP ($8F8A55), only for the boy and only while his box is visible: with at most 50 HP
// and at most a quarter of the maximum, true every 18th pass. After five times it is silent until his HP change.
bool low_hp_warning(evermore::span<std::uint8_t> wram);

}  // namespace evermore

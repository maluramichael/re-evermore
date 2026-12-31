#pragma once
// Wegprüfung der Figuren auf dem Zellraster, wie die Steuerblöcke sie brauchen: Richtung und Länge aus einem
// Zellabstand ($8FAA02, $8FA914, $8FA92E, $8FA962) und Schritte von Zelle zu Zelle gegen die Sperrformen ($8F9EB6,
// $8F9E74, $8F9E54; Tabellen $8F:A3A9-$A3F9, Sperre je Figur $909DED = cell_block) mit der Ebene der Zielzelle
// ($8FA8C5). Reine Rechnung auf der Karte; die Spuren selbst führt scene/steering.
#include <array>
#include <cstdint>

#include "core/bytes.h"
#include "world/movement.h"

namespace evermore {

// Kleine Tabellen der Wegsuche aus der ROM (Extraktion: wirft bei zu kurzer ROM).
struct PathTables {
    // Je Sperrform (0-15) die Richtungen als Bits (0 oben, 1 oben rechts, ... 7 oben links), die eine Zelle zulässt:
    // beim Verlassen ($8F:A3A9), beim Betreten von der Seite ($A3B9) und von oben oder unten ($A3C9), und bei einem
    // Schritt schräg die Nachbarn seitlich ($A3D9), senkrecht ($A3E9) und schräg ($A3F9).
    std::array<std::uint8_t, 16> leave{}, enter_side{}, enter_vertical{}, corner_side{}, corner_vertical{}, corner{};
    // Zielpunkt in der nächsten Zelle je Schrittart (0-12): $8F:9D3D (x), $8F:9D4A (y).
    std::array<std::uint8_t, 13> aim_x{}, aim_y{};
    // Drehungen beim Umgehen eines Hindernisses ($8F:A659, $A66B, $A67D, $A69F): je Folge neun Wörter, $FFFF als Ende,
    // und die Bits, die der Block danach bekommt (Wort 16 Byte hinter dem Fehlschlag).
    std::array<std::array<std::uint16_t, 18>, 4> turns{};
    // Streuung der Richtung beim geraden Lauf ohne Weg ($8F:DAB6, Index Zufall & $3E).
    std::array<std::uint16_t, 32> jitter{};
    // Drehung eines Gegners, der beim Nachladen ausweicht ($8F:DAF6, Index Zufall & $3E).
    std::array<std::uint16_t, 32> dodge{};
    // Sichtweite des Hundes in Pixeln je Stufe $0B0D ($8F:D7CB).
    std::array<std::uint16_t, 8> dog_sight{};
};
PathTables read_path_tables(Bytes rom);

// Zelle mit Ebene ($66, $67, $68 / $44).
struct PathCell {
    std::uint8_t x = 0, y = 0, level = 0;
};

// $8FAA02: Richtung (0-14) zu einem Zellabstand (Bytes mit Vorzeichen) und die Länge: |dy|, wenn dy nicht 0 ist,
// sonst |dx|.
struct Heading {
    std::uint8_t direction = 0, count = 0;
};
Heading heading(std::uint8_t dx, std::uint8_t dy);
// $8FA914: der kleinere Betrag; $8FA92E: der Unterschied der Beträge; $8FA962: die Achse mit dem größeren Betrag
// (senkrecht bei Gleichstand); $8FA94A: die Schräge nach den Vorzeichen.
std::uint8_t short_side(std::uint8_t dx, std::uint8_t dy);
std::uint8_t side_difference(std::uint8_t dx, std::uint8_t dy);
std::uint8_t long_axis(std::uint8_t dx, std::uint8_t dy);
std::uint8_t diagonal(std::uint8_t dx, std::uint8_t dy);
// $8FA9B6: Richtung zu einem Pixelabstand (Wörter mit Vorzeichen), die längere Achse, schräg nur bei Gleichstand.
std::uint16_t octant(std::uint16_t dx, std::uint16_t dy);
// $80AE77: eine der vier Richtungen (0, 4, 8, 12) zu einem Pixelabstand, die längere Achse.
std::uint16_t quadrant(std::uint16_t dx, std::uint16_t dy);
// $80ADEF: one of eight directions (0, 2, to 14) to a distance in pixels, diagonal when neither axis is twice as long
// as the other.
std::uint16_t compass(std::uint16_t dx, std::uint16_t dy);

// $8FA409: eine Zelle weiter in direction ohne Prüfung, die Ebene aus der neuen Zelle.
void step_blind(PathCell& at, int direction, const CollisionGrid& grid);

class PathWalker {
public:
    PathWalker(const CollisionGrid& grid, const MovementTables& movement, const PathTables& tables, MoverKind kind)
        : grid_(grid), movement_(movement), tables_(tables), kind_(kind) {}
    // $8F9EB6: count Schritte in direction. at steht danach auf der letzten erreichten Zelle; true, wenn alle gingen.
    // step_kind bekommt die Art des letzten Schritts (Index in aim_x/aim_y).
    bool walk(PathCell& at, int direction, int count, int* step_kind = nullptr) const;
    // $8F9E74: ein Schritt, nicht über den Rand des Rasters.
    bool one(PathCell& at, int direction, int* step_kind = nullptr) const;
    // $8F9E54: der gerade bzw. schräge Weg von from zur Zelle to ist frei und endet auf ihrer Ebene.
    bool line(PathCell from, const PathCell& to) const;

private:
    std::uint8_t block(int cell, std::uint8_t level) const;
    // Ein Schritt ab Zelle cell; nibble ist die Sperrform unter der Figur. Gibt die Art zurück, -1 wenn gesperrt.
    int cardinal(int cell, int direction, std::uint8_t level, std::uint8_t nibble) const;
    int vertical(int cell, bool up, std::uint8_t level, std::uint8_t nibble) const;
    int sideways(int cell, bool right, std::uint8_t level, std::uint8_t nibble) const;
    int slant(int cell, int direction, std::uint8_t level, std::uint8_t nibble) const;

    const CollisionGrid& grid_;
    const MovementTables& movement_;
    const PathTables& tables_;
    MoverKind kind_;
};

}  // namespace evermore

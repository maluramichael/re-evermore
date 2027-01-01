#pragma once
// Bewegung auf der Karte als reine Rechnung, nachgebaut aus dem Spielcode der Europa-ROM (Herleitung mit Adressen:
// secret-of-evermore-re docs/movement.md): Schrittweite aus dem Bildtakt $0F38, Richtung aus dem Steuerkreuz,
// Kollision gegen die Kollisionswörter der Stempel ($8FAD02 mit $8FAEF9, $8FA8F7, $909566, $909DED, $8FC279) und
// die Kamera, die der Spielerfigur folgt ($909E98). Figurenblöcke, Animationsskripte und Figuren gegen Figuren kennt
// diese Schicht nicht; das macht scene/player.
//
// Koordinaten sind Kartenpixel, Zellen 16x16. Richtungen wie im Figurenblock +$22: 0 oben, 2 oben rechts, 4 rechts,
// 6 unten rechts, 8 unten, 10 unten links, 12 links, 14 oben links.
#include <array>
#include <cstdint>
#include <functional>
#include <vector>
#include "core/span.h"

#include "core/bytes.h"
#include "world/room.h"

namespace evermore {

// Bits des Kollisionsworts einer Zelle (Wort 2 des Stempelsatzes, docs/movement.md).
constexpr std::uint16_t kAttrNibble = 0x000F;     // Sperrform (0 frei, F zu)
constexpr std::uint16_t kAttrLevel = 0x0030;      // Ebene
constexpr std::uint16_t kAttrLevelFree = 0x0040;  // Ebene frei: die Figur übernimmt die des Ziels
constexpr std::uint16_t kAttrCrossOn = 0x0100;    // mit Bits 8-11 = 3, 5, 7: Sperre je nach Figur
constexpr std::uint16_t kAttrCross = 0x0F00;
constexpr std::uint16_t kAttrRamp = 0x2000;    // Treppe oder Strömung, je nach Nibble
constexpr std::uint16_t kAttrStep = 0x4000;    // Trittauslöser
constexpr std::uint16_t kAttrButton = 0x8000;  // Knopfauslöser (B davor)

// Kleine Tabellen des Bewegungscodes aus der ROM (Extraktion: wirft bei zu kurzer ROM).
struct MovementTables {
    static constexpr int kShapeRows = 22;
    std::array<std::uint8_t, 4> phase_next{};      // $8F:B041: Bildtakt $0F38 -> nächster Wert
    std::array<std::uint8_t, 16> facing_of_pad{};  // $8F:CB93, Index Steuerkreuz (oben 8, unten 4, links 2, rechts 1)
    std::array<std::uint8_t, 16> facing_of_pad_alt{};  // $8F:CBA3, wenn die Figur +$14 Bit 14 oder 15 hat
    // Form der Sperre je Kollisions-Nibble ($90:97DA und $90:97FA zeigen auf je 16 Tabellen in Bank $90): je
    // Zeilenversatz der Fußlinie zur Zelle (Index = Versatz + 6) die Spalten, zwischen denen die Zelle sperrt.
    std::array<std::array<std::uint8_t, kShapeRows>, 16> shape_from{}, shape_to{};
    std::array<std::uint16_t, 16> ramp_nibble{};         // $90:9E78: Sperre der Zellen mit Bit 13
    std::array<std::int16_t, 8> front_dx{}, front_dy{};  // $8F:AC14, $8F:AC24: Punkt vor der Figur (Ansprechen)
    std::array<std::uint16_t, 8> four_way{};             // $90:815B: Eintrag der vier Richtungen je Blickrichtung
};
MovementTables read_movement_tables(Bytes rom);

// Bildtakt $0F38 ($8FAF7B): einmal je Bild vor den Figuren; zusammen mit dem Operanden des Bewegungsopcodes ergibt
// er die Schrittweite (Teilpixel für alle Figuren gemeinsam).
inline std::uint8_t next_phase(const MovementTables& t, std::uint8_t phase) {
    return t.phase_next[phase & 3];
}
// Opcode $42 ($D08671): Schrittweite und Richtung aus dem Operanden; negativ heißt rückwärts (Richtung ^ 8).
struct StepOrder {
    int distance = 0;
    bool backwards = false;
};
StepOrder step_order(std::int8_t operand, std::uint8_t phase);

// Wer sich bewegt, entscheidet über die Sperrbits 8-11 der Zelle ($909DED nach der Adresse des Figurenblocks:
// unter $4E89 Nebenfiguren und Gegner, $4E89 der Junge, $4F37 der Hund).
enum class MoverKind : std::uint8_t { Monster, Boy, Dog };

// Raster und Kollisionswörter einer Karte. Das Original liest außerhalb des Rasters weiter in Bank $7F; die
// Kartengrenzen ($0F4A-$0F50) halten die Formprüfung davon fern, und wo es doch passiert (Zelle unter einem Ziel
// außerhalb der Karte), verwirft die Grenze das Ziel ohnehin. Hier liefert das 0.
struct CollisionGrid {
    int width = 0, height = 0;
    evermore::span<const std::uint16_t> cells;  // je Zelle der Byteversatz des Stempelsatzes (Field::cells)
    evermore::span<const Stamp> stamps;
    int record_base = 0;  // Byteversatz des ersten Stempelsatzes (w * h * 2)
    bool contains(int x, int y) const;
    std::uint16_t attribute(int cell) const;
    std::uint16_t attribute_at(int x, int y) const;  // $90981A
};

// Grenzen der Bewegung in Kartenpixeln ($0F4A, $0F4C, $0F4E, $0F50): gültig ist min <= v < max.
struct MoveBounds {
    int x_min = 0, y_min = 0, x_max = 0, y_max = 0;
};

// Was die Bewegung am Figurenblock liest und schreibt.
struct Mover {
    MoverKind kind = MoverKind::Monster;
    std::uint16_t state = 0;      // +$10: Bit 11 ohne Kollision, Bit 10 und 7 andere Prüfarten
    std::uint16_t flags = 0;      // +$12: Bit 0 angestoßen, Bit 1 ausgewichen, Bit 2 ohne Zellwirkung (setzt move)
    std::uint16_t speed = 0;      // +$16: Bit 0 weicht nicht aus
    std::uint16_t level = 0;      // +$18: Ebene (Bits 4-5) und Bit 6
    std::uint16_t x = 0, y = 0;   // +$1A, +$1C
    std::uint16_t cell = 0;       // +$3A: Byteversatz der Zelle unter der Figur im Raster
    std::uint16_t cell_attr = 0;  // +$3C: ihr Kollisionswort
    std::uint16_t cell_pos = 0;   // +$62: Zeile * 256 + Spalte
    std::uint16_t max_step = 0;   // +$64
};

struct MoveContext {
    const CollisionGrid& grid;
    const MovementTables& tables;
    MoveBounds bounds;
    // $8FB41E: false, wenn eine andere Figur die Stelle (x, y) sperrt. Leer: frei.
    std::function<bool(int x, int y, std::uint16_t level)> actor_free;
    bool walk_through_walls = false;
};

// $8FAD02: Schritt um distance in Richtung facing mit Anstoßen, Ausweichen an Kanten und Zellwirkungen (Bit 13).
// Kommt die Figur an eine neue Stelle, setzt move Lage, Ebene und die Zellfelder ($8FC279) und gibt true zurück.
bool move(Mover& m, int distance, int facing, const MoveContext& ctx);
// $8FAEF9: may the figure stand at (x, y)? level is the level there afterwards.
bool try_at(const Mover& m, int x, int y, std::uint16_t& level, const MoveContext& ctx);
// $8FC279 ohne Schritt: Ebene und Lage übernehmen, Zellfelder neu.
void place(Mover& m, int x, int y, std::uint16_t level, const CollisionGrid& grid);

// Ebene beim Betreten einer Zelle ohne Prüfung ($8FA8C5): ihre Ebene, bei Treppen (Bit 13) dazu Bit 6, bei Bit 6
// bleibt die Ebene der Figur ohne Bit 6.
void level_from_cell(std::uint16_t attr, std::uint16_t& level);
// Ebene eines Punkts ohne Vorgeschichte ($8FA8E4, $8FA8EC): die der Zelle, mit Bit 13 zusätzlich Bit 6.
std::uint16_t cell_level(std::uint16_t attr);
// Sperre einer Zelle für eine Figur ($909DED): 0 frei, sonst das Nibble der Sperrform.
std::uint16_t cell_block(std::uint16_t attr, std::uint16_t level, MoverKind kind, const MovementTables& t);
// Ebenenprüfung des Ziels ($8FA8F7): false, wenn die Zelle auf einer anderen Ebene liegt; Treppen (Bit 13) und
// Bit 6 stellen die Ebene um.
bool level_allows(std::uint16_t attr, std::uint16_t& level);
// Formprüfung ($909566): der Fuß der Figur (15 Pixel breit) gegen die Sperrformen der bis zu vier Zellen darunter.
bool shape_free(int x, int y, std::uint16_t level, MoverKind kind, const MoveContext& ctx);

// Kamera, die der Spielerfigur folgt ($909E98). Die Werte kommen aus dem WRAM der Karte; Skripte setzen sie.
struct CameraRules {
    int left = 0, right = 0, top = 0, bottom = 0;    // $240F, $2411, $2413, $2415: Abstand der Figur zum Rand
    int min_x = 0, min_y = 0, max_x = 0, max_y = 0;  // $23E9, $23EB, $23ED, $23EF: Kartenfenster
    int view_max_x = 0, view_max_y = 0;              // $08F6, $08F8
    std::uint16_t speed = 0;                         // $242F: höchstens speed/16 Pixel je Bild
    std::uint16_t forced_x = 0xFFFF, forced_y = 0;   // $242B/$242D: Ziel aus einem Skript (Bit 15 = keins)
    std::uint16_t lock_flags = 0, lock_y = 0;        // $0F86 Bit 14 mit $0617: Obergrenze unten
    std::int16_t shake_x = 0, shake_y = 0;           // $C5, $C7
};
class CameraFollow {
public:
    std::uint16_t x = 0, y = 0;  // Ziel oben links ($BF, $C1)
    std::uint16_t frac = 0;      // Teilpixel des Tempos ($0F3A)
    // Ein Bild: folgt den Figuren an targets (Lage x, y), höchstens im Tempo der Regeln; gibt die Kamera der Karte
    // ($59, $5B) zurück.
    std::array<std::uint16_t, 2> step(const CameraRules& r, evermore::span<const std::array<std::uint16_t, 2>> targets);
};

}  // namespace evermore

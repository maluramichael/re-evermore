#pragma once
// Movement on the map as pure calculation, rebuilt from the game code of the Europe ROM (derivation with addresses:
// secret-of-evermore-re docs/movement.md): step size from the frame clock $0F38, direction from the d-pad,
// collision against the collision words of the stamps ($8FAD02 with $8FAEF9, $8FA8F7, $909566, $909DED, $8FC279) and
// the camera that follows the player figure ($909E98). This layer knows nothing of figure blocks, animation scripts
// or figures against figures; scene/player does that.
//
// Coordinates are map pixels, cells 16x16. Directions as in figure block +$22: 0 up, 2 up right, 4 right,
// 6 down right, 8 down, 10 down left, 12 left, 14 up left.
#include <array>
#include <cstdint>
#include <functional>
#include <vector>
#include "core/span.h"

#include "core/bytes.h"
#include "world/room.h"

namespace evermore {

// Bits of the collision word of a cell (word 2 of the stamp record, docs/movement.md).
constexpr std::uint16_t kAttrNibble = 0x000F;     // shape of the block (0 free, F closed)
constexpr std::uint16_t kAttrLevel = 0x0030;      // level
constexpr std::uint16_t kAttrLevelFree = 0x0040;  // level free: the figure takes over that of the target
constexpr std::uint16_t kAttrCrossOn = 0x0100;    // with bits 8-11 = 3, 5, 7: block depending on the figure
constexpr std::uint16_t kAttrCross = 0x0F00;
constexpr std::uint16_t kAttrRamp = 0x2000;    // stairs or current, depending on the nibble
constexpr std::uint16_t kAttrStep = 0x4000;    // step trigger
constexpr std::uint16_t kAttrButton = 0x8000;  // button trigger (B in front of it)

// Small tables of the movement code from the ROM (extraction: throws if the ROM is too short).
struct MovementTables {
    static constexpr int kShapeRows = 22;
    std::array<std::uint8_t, 4> phase_next{};      // $8F:B041: frame clock $0F38 -> next value
    std::array<std::uint8_t, 16> facing_of_pad{};  // $8F:CB93, index d-pad (up 8, down 4, left 2, right 1)
    std::array<std::uint8_t, 16> facing_of_pad_alt{};  // $8F:CBA3, if the figure has +$14 bit 14 or 15
    // Shape of the block per collision nibble ($90:97DA and $90:97FA point to 16 tables each in bank $90): per
    // row offset of the foot line to the cell (index = offset + 6) the columns between which the cell blocks.
    std::array<std::array<std::uint8_t, kShapeRows>, 16> shape_from{}, shape_to{};
    std::array<std::uint16_t, 16> ramp_nibble{};         // $90:9E78: block of the cells with bit 13
    std::array<std::int16_t, 8> front_dx{}, front_dy{};  // $8F:AC14, $8F:AC24: point in front of the figure (addressing)
    std::array<std::uint16_t, 8> four_way{};             // $90:815B: entry of the four directions per facing
};
MovementTables read_movement_tables(Bytes rom);

// Frame clock $0F38 ($8FAF7B): once per frame before the figures; together with the operand of the movement opcode it
// gives the step size (sub-pixels shared by all figures).
inline std::uint8_t next_phase(const MovementTables& t, std::uint8_t phase) {
    return t.phase_next[phase & 3];
}
// Opcode $42 ($D08671): step size and direction from the operand; negative means backwards (direction ^ 8).
struct StepOrder {
    int distance = 0;
    bool backwards = false;
};
StepOrder step_order(std::int8_t operand, std::uint8_t phase);

// Who moves decides about the block bits 8-11 of the cell ($909DED by the address of the figure block:
// below $4E89 side characters and enemies, $4E89 the boy, $4F37 the dog).
enum class MoverKind : std::uint8_t { Monster, Boy, Dog };

// Grid and collision words of a map. The original reads on into bank $7F outside the grid; the
// map borders ($0F4A-$0F50) keep the shape check away from it, and where it does happen (cell below a target
// outside the map), the border rejects the target anyway. Here that returns 0.
struct CollisionGrid {
    int width = 0, height = 0;
    evermore::span<const std::uint16_t> cells;  // per cell the byte offset of the stamp record (Field::cells)
    evermore::span<const Stamp> stamps;
    int record_base = 0;  // byte offset of the first stamp record (w * h * 2)
    bool contains(int x, int y) const;
    std::uint16_t attribute(int cell) const;
    std::uint16_t attribute_at(int x, int y) const;  // $90981A
};

// Borders of the movement in map pixels ($0F4A, $0F4C, $0F4E, $0F50): valid is min <= v < max.
struct MoveBounds {
    int x_min = 0, y_min = 0, x_max = 0, y_max = 0;
};

// What the movement reads and writes in the figure block.
struct Mover {
    MoverKind kind = MoverKind::Monster;
    std::uint16_t state = 0;      // +$10: bit 11 without collision, bits 10 and 7 other kinds of check
    std::uint16_t flags = 0;      // +$12: bit 0 bumped, bit 1 slid, bit 2 without cell effect (set by move)
    std::uint16_t speed = 0;      // +$16: bit 0 does not slide
    std::uint16_t level = 0;      // +$18: level (bits 4-5) and bit 6
    std::uint16_t x = 0, y = 0;   // +$1A, +$1C
    std::uint16_t cell = 0;       // +$3A: byte offset in the grid of the cell under the figure
    std::uint16_t cell_attr = 0;  // +$3C: its collision word
    std::uint16_t cell_pos = 0;   // +$62: row * 256 + column
    std::uint16_t max_step = 0;   // +$64
};

struct MoveContext {
    const CollisionGrid& grid;
    const MovementTables& tables;
    MoveBounds bounds;
    // $8FB41E: false if another figure blocks the spot (x, y). Empty: free.
    std::function<bool(int x, int y, std::uint16_t level)> actor_free;
    bool walk_through_walls = false;
};

// $8FAD02: step by distance towards facing with bumping, sliding at edges and cell effects (bit 13).
// If the figure gets to a new spot, move sets position, level and the cell fields ($8FC279) and returns true.
bool move(Mover& m, int distance, int facing, const MoveContext& ctx);
// $8FAEF9: may the figure stand at (x, y)? level is the level there afterwards.
bool try_at(const Mover& m, int x, int y, std::uint16_t& level, const MoveContext& ctx);
// $8FC279 without a step: take level and position, cell fields anew.
void place(Mover& m, int x, int y, std::uint16_t level, const CollisionGrid& grid);

// Level when entering a cell without check ($8FA8C5): its level, on stairs (bit 13) plus bit 6, with bit 6
// the level of the figure stays, without bit 6.
void level_from_cell(std::uint16_t attr, std::uint16_t& level);
// Level of a point without history ($8FA8E4, $8FA8EC): that of the cell, with bit 13 also bit 6.
std::uint16_t cell_level(std::uint16_t attr);
// Block of a cell for a figure ($909DED): 0 free, else the nibble of the block shape.
std::uint16_t cell_block(std::uint16_t attr, std::uint16_t level, MoverKind kind, const MovementTables& t);
// Level check of the target ($8FA8F7): false if the cell lies on another level; stairs (bit 13) and
// bit 6 switch the level.
bool level_allows(std::uint16_t attr, std::uint16_t& level);
// Shape check ($909566): the foot of the figure (15 pixels wide) against the block shapes of up to four cells below.
bool shape_free(int x, int y, std::uint16_t level, MoverKind kind, const MoveContext& ctx);

// Camera that follows the player figure ($909E98). The values come from the WRAM of the map; scripts set them.
struct CameraRules {
    int left = 0, right = 0, top = 0, bottom = 0;    // $240F, $2411, $2413, $2415: distance of the figure to the edge
    int min_x = 0, min_y = 0, max_x = 0, max_y = 0;  // $23E9, $23EB, $23ED, $23EF: map window
    int view_max_x = 0, view_max_y = 0;              // $08F6, $08F8
    std::uint16_t speed = 0;                         // $242F: at most speed/16 pixels per frame
    std::uint16_t forced_x = 0xFFFF, forced_y = 0;   // $242B/$242D: target from a script (bit 15 = none)
    std::uint16_t lock_flags = 0, lock_y = 0;        // $0F86 bit 14 with $0617: upper limit at the bottom
    std::int16_t shake_x = 0, shake_y = 0;           // $C5, $C7
};
class CameraFollow {
public:
    std::uint16_t x = 0, y = 0;  // target top left ($BF, $C1)
    std::uint16_t frac = 0;      // sub-pixels of the speed ($0F3A)
    // One frame: follows the figures at targets (position x, y), at most at the speed of the rules; returns the camera of
    // the map ($59, $5B).
    std::array<std::uint16_t, 2> step(const CameraRules& r, evermore::span<const std::array<std::uint16_t, 2>> targets);
};

}  // namespace evermore

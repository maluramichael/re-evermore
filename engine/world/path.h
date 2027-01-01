#pragma once
// Path check of the figures on the cell grid, as the control blocks need it: direction and length from a
// cell distance ($8FAA02, $8FA914, $8FA92E, $8FA962) and steps from cell to cell against the block shapes ($8F9EB6,
// $8F9E74, $8F9E54; tables $8F:A3A9-$A3F9, block per figure $909DED = cell_block) with the level of the target cell
// ($8FA8C5). Pure calculation on the map; scene/steering keeps the tracks itself.
#include <array>
#include <cstdint>

#include "core/bytes.h"
#include "world/movement.h"

namespace evermore {

// Small tables of the path search from the ROM (extraction: throws if the ROM is too short).
struct PathTables {
    // Per block shape (0-15) the directions as bits (0 up, 1 up right, ... 7 up left) that a cell allows:
    // on leaving ($8F:A3A9), on entering from the side ($A3B9) and from above or below ($A3C9), and for a diagonal
    // step the neighbours to the side ($A3D9), vertical ($A3E9) and diagonal ($A3F9).
    std::array<std::uint8_t, 16> leave{}, enter_side{}, enter_vertical{}, corner_side{}, corner_vertical{}, corner{};
    // Target point in the next cell per kind of step (0-12): $8F:9D3D (x), $8F:9D4A (y).
    std::array<std::uint8_t, 13> aim_x{}, aim_y{};
    // Turns when going around an obstacle ($8F:A659, $A66B, $A67D, $A69F): nine words per sequence, $FFFF as the end,
    // and the bits the block gets afterwards (word 16 bytes behind the failure).
    std::array<std::array<std::uint16_t, 18>, 4> turns{};
    // Scatter of the direction when running straight without a path ($8F:DAB6, index random & $3E).
    std::array<std::uint16_t, 32> jitter{};
    // Turn of an enemy that dodges while reloading ($8F:DAF6, index random & $3E).
    std::array<std::uint16_t, 32> dodge{};
    // Sight range of the dog in pixels per step of $0B0D ($8F:D7CB).
    std::array<std::uint16_t, 8> dog_sight{};
};
PathTables read_path_tables(Bytes rom);

// Cell with level ($66, $67, $68 / $44).
struct PathCell {
    std::uint8_t x = 0, y = 0, level = 0;
};

// $8FAA02: direction (0-14) to a cell distance (signed bytes) and the length: |dy| if dy is not 0,
// else |dx|.
struct Heading {
    std::uint8_t direction = 0, count = 0;
};
Heading heading(std::uint8_t dx, std::uint8_t dy);
// $8FA914: the smaller amount; $8FA92E: the difference of the amounts; $8FA962: the axis with the larger amount
// (vertical on a tie); $8FA94A: the diagonal by the signs.
std::uint8_t short_side(std::uint8_t dx, std::uint8_t dy);
std::uint8_t side_difference(std::uint8_t dx, std::uint8_t dy);
std::uint8_t long_axis(std::uint8_t dx, std::uint8_t dy);
std::uint8_t diagonal(std::uint8_t dx, std::uint8_t dy);
// $8FA9B6: direction to a pixel distance (signed words), the longer axis, diagonal only on a tie.
std::uint16_t octant(std::uint16_t dx, std::uint16_t dy);
// $80AE77: one of the four directions (0, 4, 8, 12) to a pixel distance, the longer axis.
std::uint16_t quadrant(std::uint16_t dx, std::uint16_t dy);
// $80ADEF: one of eight directions (0, 2, to 14) to a distance in pixels, diagonal when neither axis is twice as long
// as the other.
std::uint16_t compass(std::uint16_t dx, std::uint16_t dy);

// $8FA409: one cell further in direction without check, the level from the new cell.
void step_blind(PathCell& at, int direction, const CollisionGrid& grid);

class PathWalker {
public:
    PathWalker(const CollisionGrid& grid, const MovementTables& movement, const PathTables& tables, MoverKind kind)
        : grid_(grid), movement_(movement), tables_(tables), kind_(kind) {}
    // $8F9EB6: count steps in direction. at then stands on the last cell reached; true if all went.
    // step_kind gets the kind of the last step (index into aim_x/aim_y).
    bool walk(PathCell& at, int direction, int count, int* step_kind = nullptr) const;
    // $8F9E74: one step, not over the edge of the grid.
    bool one(PathCell& at, int direction, int* step_kind = nullptr) const;
    // $8F9E54: the straight or diagonal path from from to the cell to is free and ends on its level.
    bool line(PathCell from, const PathCell& to) const;

private:
    std::uint8_t block(int cell, std::uint8_t level) const;
    // One step from cell cell; nibble is the block shape under the figure. Returns the kind, -1 if blocked.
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

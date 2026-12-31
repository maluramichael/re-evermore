#include "world/path.h"

#include <cstddef>

namespace evermore {

namespace {

constexpr std::uint32_t kLeaveTable = 0x8FA3A9;  // sechs Tabellen zu 16 Byte, je eine Art
constexpr std::uint32_t kAimXTable = 0x8F9D3D, kAimYTable = 0x8F9D4A;
constexpr std::array<std::uint32_t, 4> kTurnTables = {0x8FA659, 0x8FA66B, 0x8FA67D, 0x8FA69F};
constexpr std::uint32_t kJitterTable = 0x8FDAB6, kDodgeTable = 0x8FDAF6;
constexpr std::uint32_t kDogSightTable = 0x8FD7CB;

// Versatz in Zellen je Richtung / 2 ($8FA46A).
constexpr std::array<int, 8> kStepX = {0, 1, 1, 1, 0, -1, -1, -1};
constexpr std::array<int, 8> kStepY = {-1, -1, 0, 1, 1, 1, 0, -1};

constexpr bool negative8(std::uint8_t v) {
    return (v & 0x80) != 0;
}
constexpr std::uint8_t abs8(std::uint8_t v) {
    return negative8(v) ? static_cast<std::uint8_t>(0x100 - v) : v;
}
constexpr std::size_t dir_index(int direction) {
    return static_cast<std::size_t>((direction >> 1) & 7);
}

}  // namespace

PathTables read_path_tables(Bytes rom) {
    PathTables t;
    const std::array<std::array<std::uint8_t, 16>*, 6> bits = {&t.leave,       &t.enter_side,      &t.enter_vertical,
                                                               &t.corner_side, &t.corner_vertical, &t.corner};
    for (std::size_t k = 0; k < bits.size(); ++k)
        for (std::size_t i = 0; i < 16; ++i) (*bits[k])[i] = read_u8(rom, hirom_to_file(kLeaveTable) + 16 * k + i);
    for (std::size_t i = 0; i < t.aim_x.size(); ++i) {
        t.aim_x[i] = read_u8(rom, hirom_to_file(kAimXTable) + i);
        t.aim_y[i] = read_u8(rom, hirom_to_file(kAimYTable) + i);
    }
    for (std::size_t k = 0; k < kTurnTables.size(); ++k)
        for (std::size_t i = 0; i < t.turns[k].size(); ++i)
            t.turns[k][i] = read_u16(rom, hirom_to_file(kTurnTables[k]) + 2 * i);
    for (std::size_t i = 0; i < t.jitter.size(); ++i) {
        t.jitter[i] = read_u16(rom, hirom_to_file(kJitterTable) + 2 * i);
        t.dodge[i] = read_u16(rom, hirom_to_file(kDodgeTable) + 2 * i);
    }
    for (std::size_t i = 0; i < t.dog_sight.size(); ++i)
        t.dog_sight[i] = read_u16(rom, hirom_to_file(kDogSightTable) + 2 * i);
    return t;
}

Heading heading(std::uint8_t dx, std::uint8_t dy) {
    if (dy == 0) {
        if (dx == 0) return {0, 0};
        return negative8(dx) ? Heading{0x0C, abs8(dx)} : Heading{0x04, dx};
    }
    const bool up = negative8(dy);
    const std::uint8_t count = abs8(dy);
    if (dx == 0) return {static_cast<std::uint8_t>(up ? 0x00 : 0x08), count};
    if (negative8(dx)) return {static_cast<std::uint8_t>(up ? 0x0E : 0x0A), count};
    return {static_cast<std::uint8_t>(up ? 0x02 : 0x06), count};
}

std::uint8_t short_side(std::uint8_t dx, std::uint8_t dy) {
    const std::uint8_t ax = abs8(dx), ay = abs8(dy);
    return negative8(static_cast<std::uint8_t>(ay - ax)) ? ay : ax;
}

std::uint8_t side_difference(std::uint8_t dx, std::uint8_t dy) {
    const bool same_sign = !negative8(static_cast<std::uint8_t>(dx ^ dy));
    return abs8(static_cast<std::uint8_t>(same_sign ? dx - dy : dx + dy));
}

std::uint8_t long_axis(std::uint8_t dx, std::uint8_t dy) {
    if (abs8(dy) >= abs8(dx)) return negative8(dy) ? 0x00 : 0x08;
    return negative8(dx) ? 0x0C : 0x04;
}

std::uint8_t diagonal(std::uint8_t dx, std::uint8_t dy) {
    if (negative8(dx)) return negative8(dy) ? 0x0E : 0x0A;
    return negative8(dy) ? 0x02 : 0x06;
}

std::uint16_t octant(std::uint16_t dx, std::uint16_t dy) {
    const std::uint16_t vertical = negative16(dy) ? 0x00 : 0x08;
    if (dx == 0) return vertical;
    const std::uint16_t ax = negative16(dx) ? wrap16(-dx) : dx, ay = negative16(dy) ? wrap16(-dy) : dy;
    if (ay == ax) {
        if (negative16(dx)) return negative16(dy) ? 0x0E : 0x0A;
        return negative16(dy) ? 0x02 : 0x06;
    }
    if (!cmp_negative(ay, ax)) return vertical;
    return negative16(dx) ? 0x0C : 0x04;
}

std::uint16_t quadrant(std::uint16_t dx, std::uint16_t dy) {
    // Die Vergleiche sind die des Originals (N-Flag von CMP): bei Gleichstand gewinnt je nach Viertel eine Achse.
    if (!negative16(dy)) {
        if (!negative16(dx)) return cmp_negative(dx, dy) ? 0x08 : 0x04;
        return cmp_negative(wrap16(-dx), dy) ? 0x08 : 0x0C;
    }
    if (!negative16(dx)) return cmp_negative(wrap16(-dx), dy) ? 0x04 : 0x00;
    return cmp_negative(dx, dy) ? 0x0C : 0x00;
}

std::uint16_t compass(std::uint16_t dx, std::uint16_t dy) {
    const bool up = negative16(dy), left = negative16(dx);
    const int across = left ? wrap16(-dx) : dx, along = up ? wrap16(-dy) : dy;
    // An axis exactly twice as long as the other: upwards the vertical one wins, downwards the horizontal one.
    const bool vertical = up ? 2 * across <= along : 2 * across < along;
    const bool horizontal = up ? across > 2 * along : across >= 2 * along;
    if (vertical) return up ? 0x00 : 0x08;
    if (horizontal) return left ? 0x0C : 0x04;
    if (up) return left ? 0x0E : 0x02;
    return left ? 0x0A : 0x06;
}

void step_blind(PathCell& at, int direction, const CollisionGrid& grid) {
    at.x = static_cast<std::uint8_t>(at.x + kStepX[dir_index(direction)]);
    at.y = static_cast<std::uint8_t>(at.y + kStepY[dir_index(direction)]);
    std::uint16_t level = at.level;
    level_from_cell(grid.attribute(at.y * (grid.width & 0xFF) + at.x), level);
    at.level = static_cast<std::uint8_t>(level);
}

std::uint8_t PathWalker::block(int cell, std::uint8_t level) const {
    return static_cast<std::uint8_t>(cell_block(grid_.attribute(cell), level, kind_, movement_) & kAttrNibble);
}

int PathWalker::cardinal(int cell, int direction, std::uint8_t level, std::uint8_t nibble) const {
    if (direction == 0 || direction == 8) return vertical(cell, direction == 0, level, nibble);
    return sideways(cell, direction == 4, level, nibble);
}

// $9EFA, $9FD3
int PathWalker::vertical(int cell, bool up, std::uint8_t level, std::uint8_t nibble) const {
    const int w = grid_.width;
    const int target = cell + (up ? -w : w);
    const std::uint8_t out = tables_.leave[nibble] & (up ? 0x83 : 0x38);
    const std::uint8_t in = tables_.enter_vertical[block(target, level)] & out;
    if (in & (up ? 0x01 : 0x10)) return up ? 0 : 4;
    // Über die Seite: der Nachbar links (sonst rechts) muss sich schräg verlassen lassen.
    struct Side {
        std::uint8_t bit;
        int dx;
        std::uint8_t exit;
        int kind;
    };
    const Side left = up ? Side{0x80, -1, 0x02, 1} : Side{0x20, -1, 0x08, 3};
    const Side right = up ? Side{0x02, 1, 0x80, 7} : Side{0x08, 1, 0x20, 5};
    for (const Side& s : {left, right}) {
        if (!(in & s.bit)) continue;
        const std::uint8_t through = tables_.leave[block(cell + s.dx, level)] & s.exit;
        return through && (tables_.enter_vertical[block(target + s.dx, level)] & through) ? s.kind : -1;
    }
    return -1;
}

// $A0AC, $A113
int PathWalker::sideways(int cell, bool right, std::uint8_t level, std::uint8_t nibble) const {
    const std::uint8_t out = tables_.leave[nibble] & (right ? 0x0E : 0xE0);
    const std::uint8_t in = tables_.enter_side[block(cell + (right ? 1 : -1), level)] & out;
    if (in & (right ? 0x04 : 0x40)) return right ? 2 : 6;
    if (in & (right ? 0x02 : 0x80)) return right ? 8 : 11;
    if (in & (right ? 0x08 : 0x20)) return right ? 9 : 10;
    return -1;
}

int PathWalker::slant(int cell, int direction, std::uint8_t level, std::uint8_t nibble) const {
    // $A17A, $A1F4, $A2E8, $A26E: seitlicher, senkrechter und schräger Nachbar müssen die Schräge zulassen.
    const std::size_t i = dir_index(direction);
    const auto bit = static_cast<std::uint8_t>(1u << i);
    const int side = cell + kStepX[i], vertical = cell + kStepY[i] * grid_.width;
    if (!(tables_.leave[nibble] & bit) || !(tables_.corner_side[block(side, level)] & bit)) return -1;
    if (!(tables_.corner_vertical[block(vertical, level)] & bit)) return -1;
    if (!(tables_.corner[block(vertical + kStepX[i], level)] & bit)) return -1;
    return static_cast<int>(i);
}

bool PathWalker::walk(PathCell& at, int direction, int count, int* step_kind) const {
    if (count == 0) return true;
    int cell = at.y * (grid_.width & 0xFF) + at.x;
    std::uint8_t nibble = block(cell, at.level);
    const std::size_t i = dir_index(direction);
    for (int n = 0; n < count; ++n) {
        const int kind =
            (direction & 2) ? slant(cell, direction, at.level, nibble) : cardinal(cell, direction, at.level, nibble);
        if (kind < 0) return false;
        cell += kStepY[i] * grid_.width + kStepX[i];
        nibble = block(cell, at.level);  // $54: mit der Ebene vor dem Schritt
        std::uint16_t level = at.level;
        level_from_cell(grid_.attribute(cell), level);
        at = {static_cast<std::uint8_t>(at.x + kStepX[i]), static_cast<std::uint8_t>(at.y + kStepY[i]),
              static_cast<std::uint8_t>(level)};
        if (step_kind) *step_kind = kind;
    }
    return true;
}

bool PathWalker::one(PathCell& at, int direction, int* step_kind) const {
    const std::size_t i = dir_index(direction);
    if ((kStepX[i] < 0 && at.x == 0) || (kStepX[i] > 0 && at.x == 0xFF)) return false;
    if ((kStepY[i] < 0 && at.y == 0) || (kStepY[i] > 0 && at.y == 0xFF)) return false;
    return walk(at, direction, 1, step_kind);
}

bool PathWalker::line(PathCell from, const PathCell& to) const {
    const Heading h = heading(static_cast<std::uint8_t>(to.x - from.x), static_cast<std::uint8_t>(to.y - from.y));
    return walk(from, h.direction, h.count) && from.level == to.level;
}

}  // namespace evermore

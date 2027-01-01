#include "world/movement.h"

#include <stdexcept>

namespace evermore {
namespace {

// Tables in the ROM (SNES addresses, banks $8F and $90 lie in the upper half, so in the ROM image).
constexpr std::uint32_t kPhaseNext = 0x8FB041;
constexpr std::uint32_t kFacingOfPad = 0x8FCB93, kFacingOfPadAlt = 0x8FCBA3;
constexpr std::uint32_t kShapeFromPointers = 0x9097DA, kShapeToPointers = 0x9097FA;
constexpr std::uint32_t kShapeBank = 0x900000;
constexpr std::uint32_t kRampNibble = 0x909E78;
constexpr std::uint32_t kFrontDx = 0x8FAC14, kFrontDy = 0x8FAC24;
constexpr std::uint32_t kFourWay = 0x90815B;
constexpr std::uint16_t kSolidNibble = 0x000F;

// figure block +$10, +$12, +$16.
constexpr std::uint16_t kStateNoCollision = 0x0800, kStateBoundsOnly = 0x0400, kStateNoActors = 0x0080;
constexpr std::uint16_t kFlagBlocked = 0x0001, kFlagSlid = 0x0002, kFlagNoCellEffect = 0x0004;
constexpr std::uint16_t kSpeedNoSlide = 0x0001;

constexpr int kFootY = 3;  // $909578: foot line 3 pixels above the position
constexpr int kFootX = 8;  // $9095B8
constexpr int kRowBase = 6, kRowsPerCell = 16;
constexpr int kRampStep = 2;
constexpr int kViewWidth = 0x100, kViewHeight = 0xE0;

std::uint32_t file_of(std::uint32_t snes) {
    return static_cast<std::uint32_t>(hirom_to_file(snes));
}

// $909DED variants of the level: $8FA8C5 (without check) and the branch with bit 13 or 6.
void take_level(std::uint16_t attr, std::uint16_t& level) {
    if (attr & kAttrLevelFree) {
        level = wrap16(level & ~kAttrLevelFree);  // $8FA8DE
    } else {
        level = wrap16((attr & kAttrLevel) | kAttrLevelFree);  // $8FA8D5
    }
}

// $90954A: only the map borders.
bool in_bounds(int x, int y, const MoveBounds& b) {
    return !cmp_negative(y, b.y_min) && cmp_negative(y, b.y_max) && !cmp_negative(x, b.x_min) &&
           cmp_negative(x, b.x_max);
}

// Sign of a step ($8FAE9B: XBA/ORA/DEC/BMI with TDC for 0 on a positive value and direct page 0).
int sign(int v) {
    return v > 0 ? 1 : (v < 0 ? -1 : 0);
}

struct Try {
    Mover& m;
    const MoveContext& ctx;
    bool at(int x, int y) {
        std::uint16_t level = 0;
        if (!try_at(m, x, y, level, ctx)) return false;
        place(m, x, y, level, ctx.grid);
        return true;
    }
    bool slid(int x, int y) {  // $8FAE8F
        if (!at(x, y)) return false;
        m.flags = wrap16(m.flags | kFlagSlid);
        return true;
    }
    bool blocked() {  // $8FAEBF
        m.flags = wrap16(m.flags | kFlagBlocked);
        return false;
    }
};

// $8FAD63/$8FAD82 with $8FAD98: stairs across the walking direction, first vertical by 2, then horizontal.
bool ramp(Try& t, int dx, int ramp_dy) {
    const int x = t.m.x, y = t.m.y;
    if (t.at(x, y + ramp_dy)) return true;
    if (t.at(x + dx, y)) return true;
    return t.blocked();
}

// $8FADF7 to $8FAEBF: step, else slide along the edge, else one pixel diagonally.
bool step_or_slide(Try& t, int dx, int dy, int distance) {
    const int x = t.m.x, y = t.m.y;
    if (dx == 0 && dy == 0 && distance != 0) return t.blocked();
    if (t.at(x + dx, y + dy)) return true;
    if ((t.m.speed & kSpeedNoSlide) || (t.m.flags & kFlagNoCellEffect)) return t.blocked();
    if (dx == 0) {
        if (t.slid(x + dy, y + dy) || t.slid(x - dy, y + dy)) return true;
    } else if (dy == 0) {
        if (t.slid(x + dx, y - dx) || t.slid(x + dx, y + dx)) return true;
    } else {
        if (t.slid(x + dx, y) || t.slid(x, y + dy)) return true;
    }
    if (t.slid(x + sign(dx), y + sign(dy))) return true;
    return t.blocked();
}

}  // namespace

bool try_at(const Mover& m, int x, int y, std::uint16_t& level, const MoveContext& ctx) {
    level = m.level;
    if (ctx.walk_through_walls) {
        if (!ctx.grid.contains(x, y) || !in_bounds(x, y, ctx.bounds)) return false;
        level_from_cell(ctx.grid.attribute_at(x, y), level);
        return true;
    }
    if (m.state & kStateNoCollision) {
        level_from_cell(ctx.grid.attribute_at(x, y), level);
        return true;
    }
    if (m.state & kStateBoundsOnly) {
        if (!in_bounds(x, y, ctx.bounds)) return false;
        level_from_cell(ctx.grid.attribute_at(x, y), level);
        return true;
    }
    if (!level_allows(ctx.grid.attribute_at(x, y), level)) return false;
    if (!shape_free(x, y, level, m.kind, ctx)) return false;
    if (m.state & kStateNoActors) return true;
    return !ctx.actor_free || ctx.actor_free(x, y, level);
}

std::uint16_t cell_level(std::uint16_t attr) {  // $8FA8EC
    const std::uint16_t level = attr & kAttrLevel;
    return (attr & kAttrRamp) ? wrap16(level | kAttrLevelFree) : level;
}

void level_from_cell(std::uint16_t attr, std::uint16_t& level) {  // $8FA8C5
    if (attr & (kAttrRamp | kAttrLevelFree)) return take_level(attr, level);
    level = wrap16(attr & kAttrLevel);
}

MovementTables read_movement_tables(Bytes rom) {
    MovementTables t;
    for (std::size_t i = 0; i < t.phase_next.size(); ++i) t.phase_next[i] = read_u8(rom, file_of(kPhaseNext) + i);
    for (std::size_t i = 0; i < 16; ++i) {
        t.facing_of_pad[i] = read_u8(rom, file_of(kFacingOfPad) + i);
        t.facing_of_pad_alt[i] = read_u8(rom, file_of(kFacingOfPadAlt) + i);
        t.ramp_nibble[i] = read_u16(rom, file_of(kRampNibble) + 2 * i);
        // The value is the index into the shape tables (16 entries); in the Europe ROM they are all 0.
        if (t.ramp_nibble[i] > kSolidNibble) throw std::runtime_error("Sperrform der Treppen $90:9E78 über 15");
        const std::uint32_t from = kShapeBank | read_u16(rom, file_of(kShapeFromPointers) + 2 * i);
        const std::uint32_t to = kShapeBank | read_u16(rom, file_of(kShapeToPointers) + 2 * i);
        for (std::size_t r = 0; r < MovementTables::kShapeRows; ++r) {
            t.shape_from[i][r] = read_u8(rom, file_of(from) + r);
            t.shape_to[i][r] = read_u8(rom, file_of(to) + r);
        }
    }
    for (std::size_t i = 0; i < 8; ++i) {
        t.front_dx[i] = static_cast<std::int16_t>(read_u16(rom, file_of(kFrontDx) + 2 * i));
        t.front_dy[i] = static_cast<std::int16_t>(read_u16(rom, file_of(kFrontDy) + 2 * i));
        t.four_way[i] = read_u16(rom, file_of(kFourWay) + 2 * i);
    }
    return t;
}

StepOrder step_order(std::int8_t operand, std::uint8_t phase) {
    // 8-bit calculation with carry out of the accumulator; the high byte is 0 (TDC in the dispatcher $9080E2).
    const auto op = static_cast<std::uint8_t>(operand);
    if (operand >= 0) return {static_cast<std::uint8_t>(op + phase) >> 2, false};
    return {static_cast<std::uint8_t>(static_cast<std::uint8_t>(~op) + 1 + phase) >> 2, true};
}

bool CollisionGrid::contains(int x, int y) const {
    constexpr int kCellSize = 16;
    constexpr int kCoordinateLimit = 0x1000;
    if (x < 0 || y < 0 || x >= kCoordinateLimit || y >= kCoordinateLimit) return false;
    const int col = x / kCellSize, row = y / kCellSize;
    return col < width && row < height &&
           static_cast<std::size_t>(row) * static_cast<std::size_t>(width) + static_cast<std::size_t>(col) <
               cells.size();
}

std::uint16_t CollisionGrid::attribute(int cell) const {
    if (cell < 0 || static_cast<std::size_t>(cell) >= cells.size()) return 0;
    const int k = (cells[static_cast<std::size_t>(cell)] - record_base) / 8;
    if (k < 0 || static_cast<std::size_t>(k) >= stamps.size()) return 0;
    return stamps[static_cast<std::size_t>(k)].collision;
}

std::uint16_t CollisionGrid::attribute_at(int x, int y) const {
    // $90981A: column and row from bits 4-11, row * width via the 8-bit multiplier.
    const int col = (x & 0x0FF0) >> 4, row = (y & 0x0FF0) >> 4;
    if (col >= width || row >= height) return 0;
    return attribute(row * width + col);
}

void place(Mover& m, int x, int y, std::uint16_t level, const CollisionGrid& grid) {
    // $8FC279: outside the grid (column >= width or row >= height) +$3A and +$3C stay.
    m.level = level;
    m.x = wrap16(x);
    m.y = wrap16(y);
    const int col = (m.x >> 4) & 0xFF;
    const int row_hi = (m.y << 4) & 0xFF00;
    m.cell_pos = wrap16(row_hi | col);
    if (col >= grid.width || (row_hi >> 8) >= grid.height) return;
    m.cell = wrap16(((row_hi >> 8) * grid.width + col) * 2);
    m.cell_attr = grid.attribute(m.cell / 2);
}

bool level_allows(std::uint16_t attr, std::uint16_t& level) {
    if (attr & (kAttrRamp | kAttrLevelFree)) {
        take_level(attr, level);
        return true;
    }
    const std::uint16_t diff = attr ^ level;
    if (diff & kAttrLevelFree) {  // the figure stands on a cell with bit 6: take the level of the target
        level = wrap16(attr & kAttrLevel);
        return true;
    }
    return (diff & kAttrLevel) == 0;
}

std::uint16_t cell_block(std::uint16_t attr, std::uint16_t level, MoverKind kind, const MovementTables& t) {
    if (attr & kAttrCrossOn) {
        const int cross = (attr >> 8) & 0xF;
        if (cross == 3 && kind == MoverKind::Monster) return kSolidNibble;
        if (cross == 5 && kind == MoverKind::Dog) return kSolidNibble;
        if (cross == 7 && kind != MoverKind::Monster) return kSolidNibble;
    }
    const auto same_level = [&]() -> std::uint16_t {
        if (attr & kAttrRamp) return t.ramp_nibble[attr & kAttrNibble];
        return wrap16(attr & kAttrNibble);
    };
    if (attr & kAttrLevelFree) return ((attr ^ level) & kAttrLevel) ? 0 : wrap16(attr & kAttrNibble);
    const std::uint16_t d = wrap16(attr - level) & kAttrLevel;
    if (d == 0) return same_level();
    if (d == 0x10) return (attr & kAttrRamp) ? t.ramp_nibble[attr & kAttrNibble] : kSolidNibble;
    if (d == 0x20) return kSolidNibble;
    return (level & kAttrLevelFree) ? same_level() : kSolidNibble;
}

bool shape_free(int x, int y, std::uint16_t level, MoverKind kind, const MoveContext& ctx) {
    const MoveBounds& b = ctx.bounds;
    if (cmp_negative(y, b.y_min) || !cmp_negative(y, b.y_max)) return false;
    if (cmp_negative(x, b.x_min) || !cmp_negative(x, b.x_max)) return false;
    const CollisionGrid& g = ctx.grid;
    const int row2 = ((wrap16(y - kFootY) >> 3) & 0xFE);  // row * 2 (byte), 8 bit
    const int col2 = ((wrap16(x) >> 3) - 1) & 0xFE;       // column * 2 (byte)
    int at = col2 + (g.width & 0xFF) * row2;              // $56: byte offset in the grid
    int row = ((y - kFootY) & 0xF) + kRowBase;            // $68
    const int col = ((x - kFootX) & 0xF) + kRowsPerCell;  // $66
    const MovementTables& t = ctx.tables;
    while (true) {
        const std::uint16_t left = cell_block(g.attribute(at / 2), level, kind, t);
        bool next_row = false;
        if (left != 0) {
            if (t.shape_from[left][static_cast<std::size_t>(row)] >= col) {
                next_row = true;
            } else if (t.shape_to[left][static_cast<std::size_t>(row)] >= col) {
                return false;
            }
        }
        if (!next_row) {
            const std::uint16_t right = cell_block(g.attribute(at / 2 + 1), level, kind, t);
            if (right != 0 && t.shape_from[right][static_cast<std::size_t>(row)] + kRowsPerCell < col &&
                t.shape_to[right][static_cast<std::size_t>(row)] + kRowsPerCell >= col)
                return false;
        }
        row -= kRowsPerCell;
        if (row < 0) return true;
        at += g.width * 2;  // $0F48
    }
}

bool move(Mover& m, int distance, int facing, const MoveContext& ctx) {
    if (static_cast<unsigned>(distance) >= m.max_step) distance = m.max_step;
    const int d = distance;
    // Jump table $8FAEC9 by the direction.
    static constexpr int kDx[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    static constexpr int kDy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    int dx = kDx[(facing >> 1) & 7] * d, dy = kDy[(facing >> 1) & 7] * d;
    Try t{m, ctx};
    if (ctx.walk_through_walls) return t.at(m.x + dx, m.y + dy) || t.blocked();
    if (!(m.flags & kFlagNoCellEffect) && (m.cell_attr & kAttrRamp)) {
        // Jump table $8FAED9 by the nibble of the cell under the figure: 1 and 2 are ramps, 8 to F push.
        static constexpr int kPushX[8] = {0, 1, 2, 1, -1, -2, -1, 0};
        static constexpr int kPushY[8] = {-2, -1, 0, 1, -1, 0, 1, 2};
        const int nibble = m.cell_attr & kAttrNibble;
        const bool odd = ((m.x ^ m.y) & 4) != 0;
        if (nibble == 0x1 && odd && dx != 0) return ramp(t, dx, dx < 0 ? kRampStep : -kRampStep);
        if (nibble == 0x2 && odd && dx != 0) return ramp(t, dx, dx < 0 ? -kRampStep : kRampStep);
        if (nibble >= 0x8) {
            dx += kPushX[nibble - 0x8];
            dy += kPushY[nibble - 0x8];
        }
    }
    return step_or_slide(t, dx, dy, distance);
}

namespace {

// $909FCE for one axis: distance to the edge at least near, at most view size - far. The second sum runs in the
// original over the carry of the first (set only when position < near).
void follow_axis(std::uint16_t& cam, std::uint16_t pos, int near, int far, int view) {
    const std::uint16_t v = wrap16(pos - near);
    if (cmp_negative(v, cam)) {
        cam = v;
        return;
    }
    const int r0 = v + near;
    const int r1 = (r0 & 0xFFFF) + far + (r0 >> 16);
    const std::uint16_t w = wrap16((r1 & 0xFFFF) + (0x10000 - view) + (r1 >> 16));
    if (!cmp_negative(w, cam)) cam = w;
}

// $909EE6: map window lo to hi - view size.
void clamp_axis(std::uint16_t& cam, int lo, int hi, int view) {
    if (cmp_negative(cam, lo)) {
        cam = wrap16(lo);
    } else if (!cmp_negative(cam + view, hi)) {
        cam = wrap16(hi - view);
    }
}

// $909F46: at most speed pixels away from the target of the model.
void limit_axis(std::uint16_t& cam, std::uint16_t old, int speed) {
    const std::uint16_t d = wrap16(cam - old);
    if (d == 0) return;
    if (d & 0x8000) {
        if (!cmp_negative(wrap16(~d), speed)) cam = wrap16(old - speed);
    } else if (!cmp_negative(d - 1, speed)) {
        cam = wrap16(old + speed);
    }
}

// $909F90: camera of the map with shaking, between 0 and max.
std::uint16_t view_axis(std::uint16_t cam, int shake, int max) {
    std::uint16_t v = wrap16(cam + shake);
    if (v & 0x8000) v = 0;
    if (!cmp_negative(v, max)) v = wrap16(max);
    return v;
}

}  // namespace

std::array<std::uint16_t, 2> CameraFollow::step(const CameraRules& r,
                                                evermore::span<const std::array<std::uint16_t, 2>> targets) {
    const std::uint16_t old_x = x, old_y = y;
    if (!(r.forced_x & 0x8000)) {
        x = r.forced_x;
        y = r.forced_y;
    } else {
        for (const auto& p : targets) {
            follow_axis(x, p[0], r.left, r.right, kViewWidth);
            follow_axis(y, p[1], r.top, r.bottom, kViewHeight);
        }
        if (r.lock_flags & 0x4000) {
            const std::uint16_t v = wrap16(r.lock_y - 0x60);
            if (cmp_negative(v, y)) y = v;
        }
        clamp_axis(x, r.min_x, r.max_x, kViewWidth);
        clamp_axis(y, r.min_y, r.max_y, kViewHeight);
    }
    int speed = r.speed >> 4;
    frac = wrap16(frac + (r.speed & 0xF));
    if (frac & 0xFFF0) {
        ++speed;
        frac &= 0xF;
    }
    limit_axis(x, old_x, speed);
    limit_axis(y, old_y, speed);
    return {view_axis(x, r.shake_x, r.view_max_x), view_axis(y, r.shake_y, r.view_max_y)};
}

}  // namespace evermore

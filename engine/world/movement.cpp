#include "world/movement.h"

namespace evermore {
namespace {

// Tabellen in der ROM (SNES-Adressen, Bänke $8F und $90 liegen in der oberen Hälfte, also im ROM-Abbild).
constexpr std::uint32_t kPhaseNext = 0x8FB041;
constexpr std::uint32_t kFacingOfPad = 0x8FCB93, kFacingOfPadAlt = 0x8FCBA3;
constexpr std::uint32_t kShapeFromPointers = 0x9097DA, kShapeToPointers = 0x9097FA;
constexpr std::uint32_t kShapeBank = 0x900000;
constexpr std::uint32_t kRampNibble = 0x909E78;
constexpr std::uint32_t kFrontDx = 0x8FAC14, kFrontDy = 0x8FAC24;
constexpr std::uint32_t kFourWay = 0x90815B;

// Kollisionswort einer Zelle (Wort 2 des Stempelsatzes).
constexpr std::uint16_t kAttrNibble = 0x000F, kAttrLevel = 0x0030, kAttrLevelFree = 0x0040;
constexpr std::uint16_t kAttrCrossBits = 0x0100;  // Bits 8-11 sperren je nach Figur
constexpr std::uint16_t kAttrRamp = 0x2000;       // Treppe oder Strömung, je nach Nibble
constexpr std::uint16_t kSolid = 0x000F;

// Figurenblock +$10, +$12, +$16.
constexpr std::uint16_t kStateNoCollision = 0x0800, kStateBoundsOnly = 0x0400, kStateNoActors = 0x0080;
constexpr std::uint16_t kFlagBlocked = 0x0001, kFlagSlid = 0x0002, kFlagNoCellEffect = 0x0004;
constexpr std::uint16_t kSpeedNoSlide = 0x0001;

constexpr int kFootY = 3;  // $909578: Fußlinie 3 Pixel über der Lage
constexpr int kFootX = 8;  // $9095B8
constexpr int kRowBase = 6, kRowsPerCell = 16;
constexpr int kRampStep = 2;
constexpr int kViewWidth = 0x100, kViewHeight = 0xE0;

std::uint16_t u16(int v) {
    return static_cast<std::uint16_t>(v);
}
// N-Flag von CMP (16 Bit): Bit 15 der Differenz.
bool negative(int a, int b) {
    return (u16(a - b) & 0x8000) != 0;
}
std::int16_t s16(std::uint16_t v) {
    return static_cast<std::int16_t>(v);
}

std::uint32_t file_of(std::uint32_t snes) {
    return static_cast<std::uint32_t>(hirom_to_file(snes));
}

// $909DED-Varianten der Ebene: $8FA8C5 (ohne Prüfung) und der Zweig mit Bit 13 oder 6.
void take_level(std::uint16_t attr, std::uint16_t& level) {
    if (attr & kAttrLevelFree) {
        level = u16(level & ~kAttrLevelFree);  // $8FA8DE
    } else {
        level = u16((attr & kAttrLevel) | kAttrLevelFree);  // $8FA8D5
    }
}
void set_level(std::uint16_t attr, std::uint16_t& level) {  // $8FA8C5
    if (attr & (kAttrRamp | kAttrLevelFree)) return take_level(attr, level);
    level = u16(attr & kAttrLevel);
}

// $90954A: nur die Kartengrenzen.
bool in_bounds(int x, int y, const MoveBounds& b) {
    return !negative(y, b.y_min) && negative(y, b.y_max) && !negative(x, b.x_min) && negative(x, b.x_max);
}

// $8FAEF9: darf die Figur nach (x, y)? level ist danach die Ebene am Ziel.
bool try_at(const Mover& m, int x, int y, std::uint16_t& level, const MoveContext& ctx) {
    level = m.level;
    if (m.state & kStateNoCollision) {
        set_level(ctx.grid.attribute_at(x, y), level);
        return true;
    }
    if (m.state & kStateBoundsOnly) {
        if (!in_bounds(x, y, ctx.bounds)) return false;
        set_level(ctx.grid.attribute_at(x, y), level);
        return true;
    }
    if (!level_allows(ctx.grid.attribute_at(x, y), level)) return false;
    if (!shape_free(x, y, level, m.kind, ctx)) return false;
    if (m.state & kStateNoActors) return true;
    return !ctx.actor_free || ctx.actor_free(x, y, level);
}

// Vorzeichen eines Schritts ($8FAE9B: XBA/ORA/DEC/BMI mit TDC für 0 bei positivem Wert und Direktseite 0).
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
        m.flags = u16(m.flags | kFlagSlid);
        return true;
    }
    bool blocked() {  // $8FAEBF
        m.flags = u16(m.flags | kFlagBlocked);
        return false;
    }
};

// $8FAD63/$8FAD82 mit $8FAD98: Treppe quer zur Laufrichtung, erst senkrecht um 2, dann waagerecht.
bool ramp(Try& t, int dx, int ramp_dy) {
    const int x = t.m.x, y = t.m.y;
    if (t.at(x, y + ramp_dy)) return true;
    if (t.at(x + dx, y)) return true;
    return t.blocked();
}

// $8FADF7 bis $8FAEBF: Schritt, sonst Ausweichen an der Kante, sonst ein Pixel schräg.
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

MovementTables read_movement_tables(Bytes rom) {
    MovementTables t;
    for (std::size_t i = 0; i < t.phase_next.size(); ++i) t.phase_next[i] = read_u8(rom, file_of(kPhaseNext) + i);
    for (std::size_t i = 0; i < 16; ++i) {
        t.facing_of_pad[i] = read_u8(rom, file_of(kFacingOfPad) + i);
        t.facing_of_pad_alt[i] = read_u8(rom, file_of(kFacingOfPadAlt) + i);
        t.ramp_nibble[i] = read_u16(rom, file_of(kRampNibble) + 2 * i);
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
    // 8-Bit-Rechnung mit Übertrag aus dem Akku; das obere Byte ist 0 (TDC im Verteiler $9080E2).
    const auto op = static_cast<std::uint8_t>(operand);
    if (operand >= 0) return {static_cast<std::uint8_t>(op + phase) >> 2, false};
    return {static_cast<std::uint8_t>(static_cast<std::uint8_t>(~op) + 1 + phase) >> 2, true};
}

std::uint16_t CollisionGrid::attribute(int cell) const {
    if (cell < 0 || static_cast<std::size_t>(cell) >= cells.size()) return 0;
    const int k = (cells[static_cast<std::size_t>(cell)] - record_base) / 8;
    if (k < 0 || static_cast<std::size_t>(k) >= stamps.size()) return 0;
    return stamps[static_cast<std::size_t>(k)].collision;
}

std::uint16_t CollisionGrid::attribute_at(int x, int y) const {
    // $90981A: Spalte und Zeile aus den Bits 4-11, Zeile * Breite über den 8-Bit-Multiplizierer.
    const int col = (x & 0x0FF0) >> 4, row = (y & 0x0FF0) >> 4;
    if (col >= width || row >= height) return 0;
    return attribute(row * width + col);
}

void place(Mover& m, int x, int y, std::uint16_t level, const CollisionGrid& grid) {
    // $8FC279: außerhalb des Rasters (Spalte >= Breite oder Zeile >= Höhe) bleiben +$3A und +$3C stehen.
    m.level = level;
    m.x = u16(x);
    m.y = u16(y);
    const int col = (m.x >> 4) & 0xFF;
    const int row_hi = (m.y << 4) & 0xFF00;
    m.cell_pos = u16(row_hi | col);
    if (col >= grid.width || (row_hi >> 8) >= grid.height) return;
    m.cell = u16(((row_hi >> 8) * grid.width + col) * 2);
    m.cell_attr = grid.attribute(m.cell / 2);
}

bool level_allows(std::uint16_t attr, std::uint16_t& level) {
    if (attr & (kAttrRamp | kAttrLevelFree)) {
        take_level(attr, level);
        return true;
    }
    const std::uint16_t diff = attr ^ level;
    if (diff & kAttrLevelFree) {  // die Figur steht auf einer Zelle mit Bit 6: Ebene des Ziels übernehmen
        level = u16(attr & kAttrLevel);
        return true;
    }
    return (diff & kAttrLevel) == 0;
}

std::uint16_t cell_block(std::uint16_t attr, std::uint16_t level, MoverKind kind, const MovementTables& t) {
    if (attr & kAttrCrossBits) {
        const int cross = (attr >> 8) & 0xF;
        if (cross == 3 && kind == MoverKind::Monster) return kSolid;
        if (cross == 5 && kind == MoverKind::Dog) return kSolid;
        if (cross == 7 && kind != MoverKind::Monster) return kSolid;
    }
    const auto same_level = [&]() -> std::uint16_t {
        if (attr & kAttrRamp) return t.ramp_nibble[attr & kAttrNibble];
        return u16(attr & kAttrNibble);
    };
    if (attr & kAttrLevelFree) return ((attr ^ level) & kAttrLevel) ? 0 : u16(attr & kAttrNibble);
    const std::uint16_t d = u16(attr - level) & kAttrLevel;
    if (d == 0) return same_level();
    if (d == 0x10) return (attr & kAttrRamp) ? t.ramp_nibble[attr & kAttrNibble] : kSolid;
    if (d == 0x20) return kSolid;
    return (level & kAttrLevelFree) ? same_level() : kSolid;
}

bool shape_free(int x, int y, std::uint16_t level, MoverKind kind, const MoveContext& ctx) {
    const MoveBounds& b = ctx.bounds;
    if (negative(y, b.y_min) || !negative(y, b.y_max)) return false;
    if (negative(x, b.x_min) || !negative(x, b.x_max)) return false;
    const CollisionGrid& g = ctx.grid;
    const int row2 = ((u16(y - kFootY) >> 3) & 0xFE);     // Zeile * 2 (Byte), 8 Bit
    const int col2 = ((u16(x) >> 3) - 1) & 0xFE;          // Spalte * 2 (Byte)
    int at = col2 + (g.width & 0xFF) * row2;              // $56: Byteversatz im Raster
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
    // Sprungtabelle $8FAEC9 nach der Richtung.
    static constexpr int kDx[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    static constexpr int kDy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    int dx = kDx[(facing >> 1) & 7] * d, dy = kDy[(facing >> 1) & 7] * d;
    Try t{m, ctx};
    if (!(m.flags & kFlagNoCellEffect) && (m.cell_attr & kAttrRamp)) {
        // Sprungtabelle $8FAED9 nach dem Nibble der Zelle unter der Figur.
        const bool odd = ((m.x ^ m.y) & 4) != 0;
        switch (m.cell_attr & kAttrNibble) {
            case 0x1:
                if (odd && dx != 0) return ramp(t, dx, dx < 0 ? kRampStep : -kRampStep);
                break;
            case 0x2:
                if (odd && dx != 0) return ramp(t, dx, dx < 0 ? -kRampStep : kRampStep);
                break;
            case 0x8:
                dy -= 2;
                break;
            case 0x9:
                ++dx, --dy;
                break;
            case 0xA:
                dx += 2;
                break;
            case 0xB:
                ++dx, ++dy;
                break;
            case 0xC:
                --dx, --dy;
                break;
            case 0xD:
                dx -= 2;
                break;
            case 0xE:
                --dx, ++dy;
                break;
            case 0xF:
                dy += 2;
                break;
            default:
                break;
        }
    }
    return step_or_slide(t, dx, dy, distance);
}

std::array<std::uint16_t, 2> CameraFollow::step(const CameraRules& r,
                                                std::span<const std::array<std::uint16_t, 2>> targets) {
    const std::uint16_t old_x = x, old_y = y;
    if (!(r.forced_x & 0x8000)) {
        x = r.forced_x;
        y = r.forced_y;
    } else {
        // $909FCE je Figur: Abstand zum Rand mindestens left/top, höchstens Bildbreite - right/bottom. Die zweite
        // Summe läuft im Original über den Übertrag der ersten (nur bei Lage < left gesetzt).
        auto follow = [](std::uint16_t& cam, std::uint16_t pos, int near, int far, int view) {
            const std::uint16_t v = u16(pos - near);
            if (negative(v, cam)) {
                cam = v;
                return;
            }
            const int r0 = v + near;
            const int r1 = (r0 & 0xFFFF) + far + (r0 >> 16);
            const std::uint16_t w = u16((r1 & 0xFFFF) + (0x10000 - view) + (r1 >> 16));
            if (!negative(w, cam)) cam = w;
        };
        for (const auto& p : targets) {
            follow(x, p[0], r.left, r.right, kViewWidth);
            follow(y, p[1], r.top, r.bottom, kViewHeight);
        }
        if (r.lock_flags & 0x4000) {
            const std::uint16_t v = u16(r.lock_y - 0x60);
            if (negative(v, y)) y = v;
        }
        auto clamp = [](std::uint16_t& cam, int lo, int hi, int view) {
            if (negative(cam, lo)) {
                cam = u16(lo);
            } else if (!negative(cam + view, hi)) {
                cam = u16(hi - view);
            }
        };
        clamp(x, r.min_x, r.max_x, kViewWidth);
        clamp(y, r.min_y, r.max_y, kViewHeight);
    }
    int speed = r.speed >> 4;
    frac = u16(frac + (r.speed & 0xF));
    if (frac & 0xFFF0) {
        ++speed;
        frac &= 0xF;
    }
    auto limit = [speed](std::uint16_t& cam, std::uint16_t old) {
        const std::uint16_t d = u16(cam - old);
        if (d == 0) return;
        if (d & 0x8000) {
            if (!negative(u16(~d), speed)) cam = u16(old - speed);
        } else if (!negative(d - 1, speed)) {
            cam = u16(old + speed);
        }
    };
    limit(x, old_x);
    limit(y, old_y);
    auto view = [](std::uint16_t cam, int shake, int max) {
        std::uint16_t v = u16(cam + shake);
        if (v & 0x8000) v = 0;
        if (!negative(v, max)) v = u16(max);
        return v;
    };
    return {view(x, r.shake_x, r.view_max_x), view(y, r.shake_y, r.view_max_y)};
}

}  // namespace evermore

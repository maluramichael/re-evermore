#include "scene/field.h"

#include <algorithm>
#include <utility>

#include "core/bytes.h"
#include "script/memory.h"

namespace evermore {
namespace {

// WRAM-Adressen des Feldzustands (Bank $7E, Versatz im Abzug).
constexpr std::size_t kWramCameraX = 0x0059, kWramCameraY = 0x005B;
constexpr std::size_t kWramAnimTimer = 0x5018, kWramAnimFrame = 0x4FE6, kWramAnimCount = 0x504A;
constexpr std::size_t kWramObjectTarget = 0x1080, kWramObjectState = 0x10D0, kWramObjectTimer = 0x1120,
                      kWramObjectsActive = 0x0FB2;
constexpr std::size_t kWramBank7F = 0x10000;  // $7F0000 im 128-KB-Abzug
constexpr std::uint8_t kTimerIdle = 0xFF;

// PPU-Multiplikation wie $211B/$211C/$2135: 16 Bit mit Vorzeichen mal 8 Bit mit Vorzeichen, Bits 8 bis 23.
std::uint16_t ppu_mul_high(std::uint16_t a, std::uint8_t b) {
    const std::int32_t p = static_cast<std::int16_t>(a) * static_cast<std::int8_t>(b);
    return static_cast<std::uint16_t>(p >> 8);
}

}  // namespace

Field::Field(const Room& room) : cells(room.grid), room_(room) {
    for (std::size_t r = 1; r < 8; ++r)
        for (std::size_t c = 0; c < 16; ++c) palette[r * 16 + c] = room.cgram[r][c];
    colors = palette;
    anim.assign(room.anims.size(), AnimState{});
    objects.assign(room.objects.size(), ObjectState{});

    for (const PaletteCycle& pc : room.cycles) register_cycle(cycles, pc.b0, pc.speed, pc.length);
}

std::uint16_t Field::tile(int layer, int cell) const {
    if (cell < 0 || static_cast<std::size_t>(cell) >= cells.size()) return 0;
    const int k = (cells[static_cast<std::size_t>(cell)] - record_base()) / 8;
    if (k < 0 || static_cast<std::size_t>(k) >= room_.stamps.size()) return 0;
    const Stamp& s = room_.stamps[static_cast<std::size_t>(k)];
    return layer == 0 ? s.bg1 : s.bg2;
}

void Field::load_families(std::size_t skipped) {
    const auto& families = room_.family_colors;
    if (skipped >= families.size()) return;
    const std::size_t rows = std::min(families.size() - skipped, kRoomBgFamilies);
    for (std::size_t r = 0; r < rows; ++r) {
        const auto first = static_cast<std::ptrdiff_t>(16 * (r + 1));
        std::copy(families[skipped + r].begin(), families[skipped + r].end(), palette.begin() + first);
    }
    std::copy(palette.begin() + 16, palette.begin() + 16 * (1 + kRoomBgFamilies), colors.begin() + 16);
}

void Field::set_camera(int x, int y) {
    cam_x_ = x;
    cam_y_ = y;
    layer_positions();
}

void Field::layer_positions() {
    const auto cx = static_cast<std::uint16_t>(cam_x_), cy = static_cast<std::uint16_t>(cam_y_);
    layer_x = {cx, cx};
    layer_y = {cy, cy};
    const int mode = room_.header[8];
    if (mode != 2 && mode != 3) return;
    // $909B7A (BG1) bzw. $909B93 (BG2) mit Parallaxe, die andere Ebene folgt der Kamera.
    const Parallax& p = parallax;
    const auto mx = static_cast<std::uint16_t>((cx - p.sub_x) * 16 + p.base);
    const auto my = static_cast<std::uint16_t>((cy - p.sub_y) * 16 + p.base);
    const std::size_t layer = mode == 2 ? 0 : 1;
    layer_x[layer] = static_cast<std::uint16_t>(ppu_mul_high(mx, static_cast<std::uint8_t>(p.mul_x)) + p.add_x);
    layer_y[layer] = static_cast<std::uint16_t>(ppu_mul_high(my, static_cast<std::uint8_t>(p.mul_y)) + p.add_y);
}

int Field::tick_animation() {
    // $90A1B9: Zeitzähler je Kanal herunter; läuft er unter 0, kommt das nächste Bild. Höchstens 10 Bildwechsel je
    // Takt, danach zählen die übrigen Kanäle nur noch herunter ($90A278).
    int budget = kAnimChangesPerTick;
    for (std::size_t x = 0; x < anim.size(); ++x) {
        AnimState& st = anim[x];
        if (st.count == 0) continue;
        st.timer = static_cast<std::int8_t>(st.timer - 1);
        if (st.timer >= 0 || budget == 0) continue;
        const auto& frames = room_.anims[x].frames;
        const int n = static_cast<int>(frames.size());
        // >= instead of the == of the original: $62 can set a picture behind the last one, there it reads on.
        st.frame = static_cast<std::uint8_t>(st.frame + 1 >= n ? 0 : st.frame + 1);
        st.timer = static_cast<std::int8_t>(st.timer + (n ? frames[st.frame].ticks : 0));
        if (st.count != 0xFF) --st.count;
        --budget;
    }
    return kAnimChangesPerTick - budget;
}

void Field::set_tile_animation(int group, std::uint16_t start, std::uint16_t end) {
    const auto in_group = [group](const AnimChannel& c) { return c.group == group; };
    const auto first = std::find_if(room_.anims.begin(), room_.anims.end(), in_group);
    const auto last = std::find_if_not(first, room_.anims.end(), in_group);
    const auto start_byte = static_cast<std::uint8_t>(start), end_byte = static_cast<std::uint8_t>(end);
    const bool restart = start_byte != 0xFF;
    for (auto channel = first; channel != last; ++channel) {
        AnimState& st = anim[static_cast<std::size_t>(channel - room_.anims.begin())];
        if (restart) {
            // The next tick changes the picture at once and counts up before it does.
            st.frame = static_cast<std::uint8_t>(start_byte == 0 ? 0xFF : start_byte - 2);
            st.timer = 0;
        }
        const int n = static_cast<int>(channel->frames.size());
        if (end >= 0x100) {
            st.count = static_cast<std::uint8_t>(end_byte + (restart ? 1 : 0));
        } else if (end_byte == 0xFF) {
            st.count = 0xFF;
        } else {
            const auto changes = static_cast<std::int8_t>(std::min<int>(end_byte, n) - st.frame);
            st.count = static_cast<std::uint8_t>(changes < 0 ? changes + n : changes);
        }
    }
}

void cycle_step(std::int8_t speed, std::uint8_t& a, std::uint8_t& b) {
    std::uint8_t& grow = speed > 0 ? a : b;
    std::uint8_t& shrink = speed > 0 ? b : a;
    ++grow;
    if (--shrink == 0) {
        shrink = grow;
        grow = 0;
    }
}

void cycle_unstep(std::int8_t speed, std::uint8_t& a, std::uint8_t& b) {
    std::uint8_t& grow = speed > 0 ? a : b;
    std::uint8_t& shrink = speed > 0 ? b : a;
    if (grow == 0) {
        grow = static_cast<std::uint8_t>(shrink - 1);
        shrink = 1;
    } else {
        --grow;
        ++shrink;
    }
}

void apply_cycle(const Field::CycleSlot& s, std::uint8_t a, std::uint8_t b,
                 const std::array<std::uint16_t, 256>& palette, std::array<std::uint16_t, 256>& colors) {
    auto at = [](int i) { return static_cast<std::size_t>(i & 0xFF); };
    for (int k = 0; k < a; ++k) colors[at(s.first + k)] = palette[at(s.first + b + k)];
    for (int k = 0; k < b; ++k) colors[at(s.first + a + k)] = palette[at(s.first + k)];
}

void register_cycle(std::array<Field::CycleSlot, 32>& slots, std::uint8_t b0, std::int8_t speed, std::uint8_t length) {
    // $90D532: Platz 2 * Zeile, bei Belegung der Nachbar darüber oder darunter.
    const int place = ((b0 & 0x70) >> 4) * 2;
    register_cycle_at(slots, place, {static_cast<std::uint8_t>(place * 8 + (b0 & 0x0F)), 0, length, 0, speed});
}

void register_cycle_at(std::array<Field::CycleSlot, 32>& slots, int place, Field::CycleSlot cycle) {
    auto at = [&](int i) -> Field::CycleSlot& { return slots[static_cast<std::size_t>(i & 31)]; };
    const auto taken = [&](int i) { return at(i).speed != 0 && at(i).first != cycle.first; };
    if (taken(place)) {
        ++place;
        if (taken(place)) place -= 2;
    }
    cycle.counter = static_cast<std::uint8_t>(cycle.speed >= 0 ? cycle.speed : -cycle.speed);
    if (cycle.speed < 0) std::swap(cycle.a, cycle.b);
    at(place) = cycle;
}

void tick_cycles(std::array<Field::CycleSlot, 32>& slots, const std::array<std::uint16_t, 256>& palette,
                 std::array<std::uint16_t, 256>& colors) {
    // $90D582: Plätze 31 bis 0 paarweise; ein Platz dreht seinen Farbabschnitt alle |speed| Takte um eins.
    for (int x = 30; x >= 0; x -= 2) {
        for (int j = 0; j < 2; ++j) {
            // NOLINTNEXTLINE(bugprone-misplaced-widening-cast): höchstens 31.
            Field::CycleSlot& s = slots[static_cast<std::size_t>(x + j)];
            if (s.speed == 0 || --s.counter != 0) continue;
            s.counter = static_cast<std::uint8_t>(s.speed > 0 ? s.speed : -s.speed);
            cycle_step(s.speed, s.a, s.b);
            apply_cycle(s, s.a, s.b, palette, colors);
        }
    }
}

void Field::tick_palettes() {
    tick_cycles(cycles, palette, colors);
}

void Field::start_stamp(int object, int step) {
    stamp_object_ = object;
    stamp_step_ = step;
    stamp_cell_ = 0;
}

void Field::run_stamp(const std::function<bool()>& may_continue,
                      const std::function<void(int, std::uint16_t, std::uint16_t)>& changed) {
    if (stamp_object_ < 0) return;
    const ObjectStep& st =
        room_.objects[static_cast<std::size_t>(stamp_object_)].steps[static_cast<std::size_t>(stamp_step_)];
    // $90A4AB geht das ganze Rechteck ab und fragt vor jeder Zelle das Budget, auch vor Zellen ohne Änderung.
    auto next = std::find_if(st.cells.begin(), st.cells.end(), [&](const ObjectStep::Cell& c) {
        // Maße des Stempelrechtecks sind Bytes.
        // NOLINTBEGIN(bugprone-misplaced-widening-cast)
        return static_cast<std::size_t>(c.dy * st.width + c.dx) >= stamp_cell_;
    });
    const auto area = static_cast<std::size_t>(st.width * st.height);
    for (; stamp_cell_ < area; ++stamp_cell_) {
        if (!may_continue()) return;
        if (next == st.cells.end() || static_cast<std::size_t>(next->dy * st.width + next->dx) != stamp_cell_) continue;
        // NOLINTEND(bugprone-misplaced-widening-cast)
        const int cell = (st.row + next->dy) * room_.width + st.col + next->dx;
        if (cell >= 0 && static_cast<std::size_t>(cell) < cells.size()) {
            const std::uint16_t old = cells[static_cast<std::size_t>(cell)];
            const auto now = static_cast<std::uint16_t>(old ^ next->xor_value);
            cells[static_cast<std::size_t>(cell)] = now;
            if (changed) changed(cell, old, now);
        }
        ++next;
    }
    stamp_object_ = -1;
}

void Field::set_object(int index, int target, bool immediate) {
    if (index < 0 || static_cast<std::size_t>(index) >= objects.size()) return;
    ObjectState& o = objects[static_cast<std::size_t>(index)];
    const int max = static_cast<int>(room_.objects[static_cast<std::size_t>(index)].steps.size());
    int t = target & 0xFF;
    if (t & 0x80) t = 0;
    if (static_cast<std::int8_t>(t - max) >= 0) t = max;
    o.target = static_cast<std::uint8_t>(t);
    objects_active_ = 1;
    if (t == o.state) {
        o.timer = kTimerIdle;
        return;
    }
    o.timer = immediate ? kTimerIdle : 0;
    if (!immediate) return;
    // $90A3B1: alle Schritte sofort. Das Original schiebt dabei die Fenstergrenzen aus dem Bild, schreibt also nur
    // das Raster; ein noch laufender Stempel wird vorher fertig gemacht (Bildwartezeiten nicht nachgebaut).
    auto always = [] { return true; };
    run_stamp(always, nullptr);
    while (o.state != t) {
        if (o.state < t) {
            start_stamp(index, o.state++);
        } else {
            start_stamp(index, --o.state);
        }
        run_stamp(always, nullptr);
    }
}

void Field::tick_objects() {
    // $90A421: höchstens ein Objekt macht je Takt einen Schritt (das höchste, dessen Zähler abgelaufen ist).
    const int n = static_cast<int>(objects.size());
    auto count_down = [&](int from) {
        for (int x = from; x >= 0; --x) {
            std::uint8_t& tm = objects[static_cast<std::size_t>(x)].timer;
            if (tm >= 1 && tm <= 0x7F) --tm;
        }
    };
    if (n == 0 || objects_active_ == 0) return;
    if (stamping()) return count_down(n - 1);
    objects_active_ = 0;
    for (int x = n - 1; x >= 0; --x) {
        ObjectState& o = objects[static_cast<std::size_t>(x)];
        if (o.timer & 0x80) continue;
        ++objects_active_;
        // NOLINTNEXTLINE(bugprone-inc-dec-in-conditions): && legt die Reihenfolge fest, das Herunterzählen ist Absicht.
        if (o.timer != 0 && --o.timer != 0) continue;
        const bool up = static_cast<std::int8_t>(o.state - o.target) < 0;
        if (up) {
            start_stamp(x, o.state++);
        } else {
            start_stamp(x, --o.state);
        }
        const auto& steps = room_.objects[static_cast<std::size_t>(x)].steps;
        o.timer = o.state == o.target ? kTimerIdle : steps[o.state].delay;
        count_down(up ? x - 1 : x);  // abwärts zählt das Original den neuen Zähler gleich einmal mit herunter
        return;
    }
}

void Field::restore_palette_from_wram(evermore::span<const std::uint8_t> w) {
    if (w.size() < 0x20000) return;
    for (std::size_t i = 0; i < palette.size(); ++i) palette[i] = read_u16(w, script::kPaletteBuffer + 2 * i);
    colors = palette;
    for (const CycleSlot& s : cycles)
        if (s.speed != 0) apply_cycle(s, s.a, s.b, palette, colors);
}

void Field::restore_from_wram(evermore::span<const std::uint8_t> w) {
    if (w.size() < 0x20000) return;
    if (const std::uint16_t skipped = read_u16(w, script::kFamiliesLoaded); skipped != 0) load_families(skipped);
    cam_x_ = read_u16(w, kWramCameraX);
    cam_y_ = read_u16(w, kWramCameraY);
    parallax = {w[script::kParallaxX],
                w[script::kParallaxY],
                read_u16(w, script::kParallaxSubX),
                read_u16(w, script::kParallaxSubY),
                read_u16(w, script::kCamFraction),
                read_u16(w, script::kParallaxAddX),
                read_u16(w, script::kParallaxAddY)};
    layer_positions();
    for (std::size_t i = 0; i < cells.size(); ++i) cells[i] = read_u16(w, kWramBank7F + 2 * i);
    for (std::size_t x = 0; x < anim.size(); ++x)
        anim[x] = {static_cast<std::int8_t>(w[kWramAnimTimer + x]), w[kWramAnimFrame + x], w[kWramAnimCount + x]};
    for (std::size_t x = 0; x < cycles.size(); ++x) {
        CycleSlot& s = cycles[x];
        s = {w[kCycleFirst + x], w[kCycleA + x], w[kCycleB + x], w[kCycleCounter + x],
             static_cast<std::int8_t>(w[kCycleSpeed + x])};
        if (s.speed != 0) apply_cycle(s, s.a, s.b, palette, colors);
    }
    // Ein Stempel, der beim Abzug noch läuft ($B0 != 0), wird nicht übernommen.
    for (std::size_t x = 0; x < objects.size(); ++x)
        objects[x] = {w[kWramObjectState + x], w[kWramObjectTarget + x], w[kWramObjectTimer + x]};
    objects_active_ = w[kWramObjectsActive];
}

}  // namespace evermore

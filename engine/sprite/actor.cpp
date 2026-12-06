#include "sprite/actor.h"

#include <algorithm>
#include <optional>

#include "core/bytes.h"

namespace evermore {
namespace {

// WRAM der Figurenkette und des Bezugs.
constexpr std::size_t kWramActorHead = 0x3DDF;  // erste Figur, weiter über +$5E
constexpr std::size_t kNext = 0x5E, kBody = 0x06, kFeet = 0x09, kPalette = 0x0C, kState = 0x10, kFlags = 0x12;
constexpr std::size_t kLevel = 0x18, kX = 0x1A, kY = 0x1C, kHeight = 0x1E, kVisibility = 0x3C, kDrawKind = 0x82;
constexpr std::size_t kWramCamX = 0x59, kWramCamY = 0x5B, kWramScrollMode = 0x241F, kWramBg1X = 0x010E;
constexpr std::size_t kWramBg1Y = 0x0110, kWramPrioFlag = 0x23C1, kWramHighThreshold = 0x23C5;
constexpr int kMaxActors = 256;  // Schutz gegen eine kaputte Kette im Abzug

constexpr std::uint16_t kKeyFeet = 10;  // $CFC68F: untere Ebene 10 Schlüsselpunkte hinter der oberen

struct Node {
    SpriteDraw draw;
    std::uint16_t key = 0;
    int order = 0;  // Einfügereihenfolge
};

// $8FC708: Attributwort ($06/$07) aus Ebene und Sichtbarkeit; leer, wenn die Figur nicht zu sehen ist.
std::optional<std::uint16_t> attribute(const Actor& a, const ActorView& v) {
    std::uint16_t base = 0;
    if ((a.state & 0x0400) && v.prio_flag != 0) {
        base = 0xCC30;
    } else {
        const std::uint16_t vis = a.visibility;
        if (((vis ^ 0x0800) & 0x0F00) == 0) return std::nullopt;
        const int want = vis & 0x30, level = a.level & 0x30;
        if (level == want) {
            if (vis & 0x1000)
                base = 0xCC30;
            else
                base = ((vis ^ 0x0400) & 0x0F00) != 0 ? 0xCC20 : 0xFC20;
        } else {
            base = level < want ? 0xCC30 : 0xCC20;
        }
    }
    return static_cast<std::uint16_t>(base | (a.palette != 0 ? a.palette : 0x0200));
}

struct Placement {
    std::uint16_t x, y, attr, key;
};

// $8FC708 ab $CFC765: Bildschirmlage und Sortierschlüssel (Bildzeile plus Ebenenzuschlag, $08).
std::optional<Placement> place(const Actor& a, const ActorView& v) {
    const auto attr = attribute(a, v);
    if (!attr) return std::nullopt;
    auto x = static_cast<std::uint16_t>(a.x - v.cam_x);
    auto y = static_cast<std::uint16_t>(a.y - v.cam_y);
    const std::uint16_t level = a.level & 0x30;
    if (level == 0 && v.scroll_mode == 2) {
        x = static_cast<std::uint16_t>(a.x - v.bg1_x);
        y = static_cast<std::uint16_t>(a.y - v.bg1_y + 1);
    }
    const auto k = static_cast<std::uint16_t>(((level ^ 0x30) << 1) + 0x40 + y);
    if (k & 0xFE00) return std::nullopt;
    return Placement{x, y, *attr, static_cast<std::uint16_t>(k + 0x80)};
}

SpriteDraw draw_of(std::uint16_t x, std::uint16_t y, std::uint16_t attr, std::uint32_t ptr) {
    SpriteDraw d;
    d.x = x;
    d.y = y;
    d.attr = static_cast<std::uint8_t>(attr);
    d.mask = static_cast<std::uint8_t>((attr >> 8) & 0xFE);  // $80903F löscht Bit 0
    d.metasprite = ptr;
    return d;
}

// $CFC662: untere Ebene, dann obere; eine Ebene ohne Zeiger (Bank und High-Byte 0) fehlt. Der Körper steht
// height/16 Pixel höher; ab der Höhe $23C5 bekommt er Priorität 3 und die Maskenbits 4-5 fallen weg.
void add_nodes(const Actor& a, const Placement& p, const ActorView& v, std::vector<Node>& nodes) {
    if ((a.feet >> 8) != 0 && !a.hide_feet)
        nodes.push_back({draw_of(p.x, p.y, p.attr, a.feet), static_cast<std::uint16_t>(p.key - kKeyFeet),
                         static_cast<int>(nodes.size())});
    if ((a.body >> 8) == 0 || a.hide_body) return;
    const auto h = static_cast<std::int16_t>(a.height);
    if (h < 0) return;
    std::uint16_t attr = p.attr, y = p.y;
    if (h > 0) {
        if (static_cast<std::int16_t>(a.height - v.high_threshold) >= 0)
            attr = static_cast<std::uint16_t>((attr & 0xCFFF) | 0x0030);
        y = static_cast<std::uint16_t>(y - (a.height >> 4));
    }
    nodes.push_back({draw_of(p.x, y, attr, a.body), p.key, static_cast<int>(nodes.size())});
}

// $809609 sortiert in 16 Fächer nach Schlüssel-Bits 6-9 ein (Anker als Grenzen), innerhalb aufsteigend, ein neuer
// Knoten über allen gleichen; $8096BA arbeitet vom höchsten Fach und Schlüssel abwärts ab. Gilt für Schlüssel
// unter $8000 (Vergleiche teils mit, teils ohne Vorzeichen).
bool walked_before(const Node& a, const Node& b) {
    const int fa = (a.key & 0x3C0) >> 6, fb = (b.key & 0x3C0) >> 6;
    if (fa != fb) return fa > fb;
    if (a.key != b.key) return a.key > b.key;
    return a.order > b.order;
}

}  // namespace

std::vector<SpriteDraw> display_list(std::span<const Actor> actors, const ActorView& view) {
    std::vector<Node> nodes;
    for (const Actor& a : actors) {
        if (a.draw_kind != 0) continue;  // 2: nur Lage ($CFC6EF); 4: eigene Routine $8FC801, nicht nachgebaut
        if (const auto p = place(a, view)) add_nodes(a, *p, view, nodes);
    }
    std::sort(nodes.begin(), nodes.end(), walked_before);
    std::vector<SpriteDraw> out;
    out.reserve(nodes.size());
    for (const Node& n : nodes) out.push_back(n.draw);
    return out;
}

Actor actor_from_bytes(std::span<const std::uint8_t> mem, std::size_t e) {
    auto ptr24 = [&](std::size_t at) { return static_cast<std::uint32_t>(read_u16(mem, at) | mem[at + 2] << 16); };
    Actor a;
    a.x = read_u16(mem, e + kX);
    a.y = read_u16(mem, e + kY);
    a.height = read_u16(mem, e + kHeight);
    a.level = read_u16(mem, e + kLevel) & 0x30;
    a.feet = ptr24(e + kFeet);
    a.body = ptr24(e + kBody);
    const std::uint16_t flags = read_u16(mem, e + kFlags);
    a.hide_feet = (flags & 0x4000) != 0;
    a.hide_body = (flags & 0x8000) != 0;
    a.palette = read_u16(mem, e + kPalette);
    a.state = read_u16(mem, e + kState);
    a.visibility = read_u16(mem, e + kVisibility);
    a.draw_kind = read_u16(mem, e + kDrawKind);
    return a;
}

std::vector<Actor> actors_from_wram(std::span<const std::uint8_t> wram) {
    std::vector<Actor> out;
    for (std::size_t e = read_u16(wram, kWramActorHead); e != 0 && out.size() < kMaxActors;
         e = read_u16(wram, e + kNext))
        out.push_back(actor_from_bytes(wram, e));
    return out;
}

ActorView actor_view_from_wram(std::span<const std::uint8_t> wram) {
    ActorView v;
    v.cam_x = read_u16(wram, kWramCamX);
    v.cam_y = read_u16(wram, kWramCamY);
    v.scroll_mode = read_u16(wram, kWramScrollMode);
    v.bg1_x = read_u16(wram, kWramBg1X);
    v.bg1_y = read_u16(wram, kWramBg1Y);
    v.prio_flag = read_u16(wram, kWramPrioFlag);
    v.high_threshold = read_u16(wram, kWramHighThreshold);
    return v;
}

}  // namespace evermore

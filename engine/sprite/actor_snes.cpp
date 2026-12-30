#include "sprite/actor_snes.h"

#include <algorithm>
#include <optional>

namespace evermore {
namespace {

// Attributwort ($06 = OAM-Attribut, $07 = Maske der Stückflags) nach $8FC708.
constexpr std::uint16_t kMaskNoChunkPriority = 0xCC00;  // Stücke ohne eigene Priorität und Palette
constexpr std::uint16_t kMaskChunkPriority = 0xFC00;    // Stücke setzen ihre Priorität selbst
constexpr std::uint16_t kChunkPaletteMask = 0x0200;     // +$0C = 0: Stücke bringen ihre Palette mit
constexpr std::uint16_t kPriority3 = 0x0030, kPriority2 = 0x0020;
constexpr std::uint16_t kHighClear = 0xCFFF;       // $CFC6C2: hoch über dem Boden, Maskenbits 4-5 weg
constexpr std::uint16_t kShotAttributes = 0xC030;  // $90DBE5: Priorität 3, die Stücke bringen nur die Spiegelung mit
constexpr std::uint8_t kWalkerMaskClear = 0x01;    // $80903F löscht Bit 0 der Maske

// Sortierschlüssel ($08): Bildzeile plus Ebenenzuschlag; Schlüssel mit Bits 9-15 vor dem Zuschlag $80 sind nicht
// zu sehen. Die untere Ebene steht 10 Punkte dahinter ($CFC68F).
constexpr int kKeyLevelBase = 0x40, kKeyOffset = 0x80, kKeyFeet = 10;
constexpr std::uint16_t kKeyInvalid = 0xFE00;
constexpr int kLevelShift = 4;
constexpr std::uint16_t kScrollFollowsBg1 = 2;

struct Node {
    SpriteDraw draw;
    std::uint16_t key = 0;
    int order = 0;  // Einfügereihenfolge
};

struct Placement {
    std::uint16_t x, y, attr, key;
};

std::uint16_t attribute_word(const Actor& a) {
    std::uint16_t w = a.priority >= 3 ? kPriority3 : kPriority2;
    w |= a.own_priority ? kMaskChunkPriority : kMaskNoChunkPriority;
    if (a.chunk_palette) return static_cast<std::uint16_t>(w | kChunkPaletteMask);
    return static_cast<std::uint16_t>(w | a.palette << 1 | (a.flip_x ? 0x40 : 0) | (a.flip_y ? 0x80 : 0) |
                                      a.other_attributes);
}

// $8FC765 ff.: Bildschirmlage und Schlüssel.
std::optional<Placement> place(const Actor& a, const ActorView& v) {
    if (!a.visible) return std::nullopt;
    auto x = static_cast<std::uint16_t>(a.x - v.cam_x);
    auto y = static_cast<std::uint16_t>(a.y - v.cam_y);
    const int level = (a.level & 3) << kLevelShift;
    if (level == 0 && v.scroll_mode == kScrollFollowsBg1) {
        x = static_cast<std::uint16_t>(a.x - v.bg1_x);
        y = static_cast<std::uint16_t>(a.y - v.bg1_y + 1);
    }
    const auto k = static_cast<std::uint16_t>(((level ^ 0x30) << 1) + kKeyLevelBase + y);
    if (k & kKeyInvalid) return std::nullopt;
    return Placement{x, y, attribute_word(a), static_cast<std::uint16_t>(k + kKeyOffset)};
}

SpriteDraw draw_of(std::uint16_t x, std::uint16_t y, std::uint16_t attr, std::uint32_t ptr) {
    SpriteDraw d;
    d.x = x;
    d.y = y;
    d.attr = static_cast<std::uint8_t>(attr);
    d.mask = static_cast<std::uint8_t>((attr >> 8) & ~kWalkerMaskClear);
    d.metasprite = ptr;
    return d;
}

// $8FC662: untere Ebene, dann obere; eine Ebene ohne Zeiger (Bank und High-Byte 0) fehlt. Ab der Höhe $23C5 steht
// der Körper mit Priorität 3 vor allem.
void add_nodes(const Actor& a, const Placement& p, const ActorView& v, std::vector<Node>& nodes) {
    if ((a.feet >> 8) != 0 && !a.hide_feet)
        nodes.push_back({draw_of(p.x, p.y, p.attr, a.feet), static_cast<std::uint16_t>(p.key - kKeyFeet),
                         static_cast<int>(nodes.size())});
    if ((a.body >> 8) == 0 || a.hide_body || a.height < 0) return;
    std::uint16_t attr = p.attr, y = p.y;
    if (a.height > 0) {
        if (static_cast<std::int16_t>(a.height - v.high_threshold) >= 0)
            attr = static_cast<std::uint16_t>((attr & kHighClear) | kPriority3);
        y = static_cast<std::uint16_t>(y - (static_cast<std::uint16_t>(a.height) >> 4));
    }
    nodes.push_back({draw_of(p.x, y, attr, a.body), p.key, static_cast<int>(nodes.size())});
}

// $8FC801: one picture per segment, sorted by the key of the figure plus its own order.
void add_segments(const Actor& a, const Placement& p, std::vector<Node>& nodes) {
    for (const segments::Segment& s : a.parts) {
        const auto key = static_cast<std::uint16_t>(p.key + s.order);
        if (static_cast<std::int16_t>(key) <= 0) continue;
        nodes.push_back({draw_of(static_cast<std::uint16_t>(p.x + s.at.x), static_cast<std::uint16_t>(p.y + s.at.y),
                                 p.attr, s.picture),
                         key, static_cast<int>(nodes.size())});
    }
}

// $90DBC1: ein Geschoss steht mit Priorität 3 in der Liste; der Schlüssel kommt von seinem Standpunkt.
void add_shot(const ShotSprite& s, const ActorView& v, std::vector<Node>& nodes) {
    const int level = (s.level & 3) << kLevelShift;
    const auto ground = static_cast<std::uint16_t>(s.y - v.cam_y);
    const auto k = static_cast<std::uint16_t>(((level ^ 0x30) << 1) + kKeyLevelBase + ground);
    if (k & kKeyInvalid) return;
    const auto attr = static_cast<std::uint16_t>(s.attributes | kShotAttributes);
    nodes.push_back({draw_of(static_cast<std::uint16_t>(s.x - v.cam_x), static_cast<std::uint16_t>(s.shown_y - v.cam_y),
                             attr, s.sprite),
                     static_cast<std::uint16_t>(k + kKeyOffset), static_cast<int>(nodes.size())});
}

// $809609 sortiert in 16 Fächer nach Schlüssel-Bits 6-9 ein (Anker als Grenzen), innerhalb aufsteigend, ein neuer
// Knoten über allen gleichen; $8096BA arbeitet vom höchsten Fach und Schlüssel abwärts ab. Gilt für Schlüssel
// unter $8000 (die Suche vergleicht abwärts mit, aufwärts ohne Vorzeichen).
bool walked_before(const Node& a, const Node& b) {
    const int fa = (a.key & 0x3C0) >> 6, fb = (b.key & 0x3C0) >> 6;
    if (fa != fb) return fa > fb;
    if (a.key != b.key) return a.key > b.key;
    return a.order > b.order;
}

}  // namespace

std::vector<SpriteDraw> actor_draws(evermore::span<const Actor> actors, const ActorView& view,
                                    evermore::span<const ShotSprite> shots) {
    std::vector<Node> nodes;
    for (const Actor& a : actors) {
        if (a.draw_kind != 0 && a.draw_kind != kDrawSegments) continue;  // 2: only its place ($8FC6EF)
        const auto p = place(a, view);
        if (!p) continue;
        if (a.draw_kind == kDrawSegments)
            add_segments(a, *p, nodes);
        else
            add_nodes(a, *p, view, nodes);
    }
    for (const ShotSprite& s : shots) add_shot(s, view, nodes);
    std::sort(nodes.begin(), nodes.end(), walked_before);
    std::vector<SpriteDraw> out;
    out.reserve(nodes.size());
    for (const Node& n : nodes) out.push_back(n.draw);
    return out;
}

}  // namespace evermore

#include "sprite/actor_snes.h"

#include <algorithm>
#include <optional>

namespace evermore {
namespace {

// Attribute word ($06 = OAM attribute, $07 = chunk flag mask) from $8FC708.
constexpr std::uint16_t kMaskNoChunkPriority = 0xCC00;  // chunks have no own priority or palette
constexpr std::uint16_t kMaskChunkPriority = 0xFC00;    // chunks set their own priority
constexpr std::uint16_t kChunkPaletteMask = 0x0200;     // +$0C = 0: chunks use their own palette
constexpr std::uint16_t kPriority3 = 0x0030, kPriority2 = 0x0020;
constexpr std::uint16_t kHighClear = 0xCFFF;       // $CFC6C2: above ground, clear mask bits 4-5
constexpr std::uint16_t kShotAttributes = 0xC030;  // $90DBE5: priority 3, chunks only provide mirroring
constexpr std::uint8_t kWalkerMaskClear = 0x01;    // $80903F clears bit 0 of the mask

// Sort key ($08): image row plus level offset; keys with bits 9-15 set before adding $80 are not
// zu sehen. Die untere Ebene steht 10 Punkte dahinter ($CFC68F).
constexpr int kKeyLevelBase = 0x40, kKeyOffset = 0x80, kKeyFeet = 10;
constexpr std::uint16_t kKeyInvalid = 0xFE00;
constexpr int kLevelShift = 4;
constexpr std::uint16_t kScrollFollowsBg1 = 2;

struct Node {
    SpriteDraw draw;
    std::uint16_t key = 0;
    int order = 0;  // insertion order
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

// $8FC765 onward: screen position and key.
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

// $8FC662: lower level, then upper; a level without a pointer (bank and high byte 0) is absent. From height $23C5,
// the body is drawn in front of everything with priority 3.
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

// $90DBC1: a projectile is in the list with priority 3; its key comes from its position.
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

// $809609 sorts into 16 buckets by key bits 6-9 (anchors as boundaries), ascending within each, with a new node
// above all equal keys; $8096BA processes from the highest bucket and key downward. Applies to keys below $8000
// (the search compares descending as signed, ascending as unsigned).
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

#pragma once
// Actors as meaningful state: map position, height, level, current image (two metasprite levels), visibility,
// priority against the background, palette, and mirroring. sprite/actor_snes turns this into draw commands for the
// SNES output (OAM attribute, mask, sort key); none of those are stored here.
//
// actors_from_wram() reads actors from a WRAM dump (actor chain $3DDF) until scripts and movement are
// available. It interprets the actor fields according to $8FC708 (addresses in actor.cpp).
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "sprite/segments.h"

namespace evermore {

constexpr std::uint16_t kDrawSegments = 4;

struct Actor {
    std::uint16_t x = 0, y = 0;  // map pixels
    std::int16_t height = 0;     // above ground: body is height/16 pixels higher; negative means no body
    std::uint8_t level = 0;      // level 0 to 3: reference for sorting and camera
    std::uint32_t feet = 0;      // lower-level metasprite (shadow, feet), 24-bit pointer, 0 = none
    std::uint32_t body = 0;      // upper-level metasprite
    bool hide_feet = false, hide_body = false;
    bool visible = true;
    std::uint8_t priority = 2;  // relative to the background, 2 or 3
    bool own_priority = false;  // metasprite chunks may set their own priority
    bool chunk_palette = true;  // no shared palette: chunks use their own
    std::uint8_t palette = 0;   // OBJ palette 0 to 7
    bool flip_x = false, flip_y = false;
    std::uint16_t other_attributes = 0;    // remaining actor attribute bits, passed through unchanged
    std::uint16_t draw_kind = 0;           // 0: its own picture, 2: only its place, kDrawSegments: its segments
    std::vector<segments::Segment> parts;  // its segments, from the head on
};

// References: camera, room scroll type (at 2, level 0 actors follow BG1), and the height above which the body is
// drawn in front of everything.
struct ActorView {
    std::uint16_t cam_x = 0, cam_y = 0;
    std::uint16_t scroll_mode = 0;
    std::uint16_t bg1_x = 0, bg1_y = 0;
    std::uint16_t high_threshold = 0;
};

// Projectile as an image: ground position (determines sorting), row raised by the launch height,
// level, metasprite, and attribute word (palette and mirroring).
struct ShotSprite {
    std::uint16_t x = 0, y = 0;  // map pixels
    std::uint16_t shown_y = 0;
    std::uint8_t level = 0;  // level 0 to 3
    std::uint32_t sprite = 0;
    std::uint16_t attributes = 0;
};

// Read an actor block at offset at in a WRAM dump or a standalone block. prio_flag is $7E23C1.
// Throws if the whole block does not fit in mem when entering from a dump.
Actor actor_from_bytes(evermore::span<const std::uint8_t> mem, std::size_t at, std::uint16_t prio_flag);
// The same for the figure at address at of a whole WRAM image, with its segments.
Actor actor_in_wram(evermore::span<const std::uint8_t> wram, std::size_t at, std::uint16_t prio_flag);
// Read the actor chain and its frame of reference from a WRAM dump (128 KB, $7E0000 at 0). Throws for a short dump or
// more than 256 actors.
std::vector<Actor> actors_from_wram(evermore::span<const std::uint8_t> wram);
// Non-throwing: true if wram is a full dump and the actor chain has at most 256 actors entirely within WRAM. For
// handoff during a game tick, before it is read as a dump.
bool actor_chain_valid(evermore::span<const std::uint8_t> wram);
ActorView actor_view_from_wram(evermore::span<const std::uint8_t> wram);

}  // namespace evermore

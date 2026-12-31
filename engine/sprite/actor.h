#pragma once
// Actors as meaningful state: map position, height, level, current image (two metasprite levels), visibility,
// priority against the background, palette, and mirroring. sprite/actor_snes turns this into draw commands for the
// SNES output (OAM attribute, mask, sort key); none of those are stored here.
//
// actors_from_wram() liest die Figuren aus einem WRAM-Abzug (Figurenkette $3DDF), solange Skripte und Bewegung
// fehlen; die Umrechnung der Figurenfelder in Bedeutung folgt $8FC708 (Adressen in actor.cpp).
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "sprite/segments.h"

namespace evermore {

constexpr std::uint16_t kDrawSegments = 4;

struct Actor {
    std::uint16_t x = 0, y = 0;  // Kartenpixel
    std::int16_t height = 0;     // above ground: body is height/16 pixels higher; negative means no body
    std::uint8_t level = 0;      // level 0 to 3: reference for sorting and camera
    std::uint32_t feet = 0;      // lower-level metasprite (shadow, feet), 24-bit pointer, 0 = none
    std::uint32_t body = 0;      // Metasprite der oberen Ebene
    bool hide_feet = false, hide_body = false;
    bool visible = true;
    std::uint8_t priority = 2;  // gegen den Hintergrund, 2 oder 3
    bool own_priority = false;  // metasprite chunks may set their own priority
    bool chunk_palette = true;  // no shared palette: chunks use their own
    std::uint8_t palette = 0;   // OBJ-Palette 0 bis 7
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
// Ebene, Metasprite und Attributwort (Palette, Spiegelung).
struct ShotSprite {
    std::uint16_t x = 0, y = 0;  // Kartenpixel
    std::uint16_t shown_y = 0;
    std::uint8_t level = 0;  // Ebene 0 bis 3
    std::uint32_t sprite = 0;
    std::uint16_t attributes = 0;
};

// Figur aus einem Figurenblock ab Versatz at (WRAM-Abzug oder einzelner Block); prio_flag ist $7E23C1. Wirft, wenn
// der Block nicht ganz in mem liegt (Einstieg aus einem Abzug).
Actor actor_from_bytes(evermore::span<const std::uint8_t> mem, std::size_t at, std::uint16_t prio_flag);
// The same for the figure at address at of a whole WRAM image, with its segments.
Actor actor_in_wram(evermore::span<const std::uint8_t> wram, std::size_t at, std::uint16_t prio_flag);
// Figurenkette und Bezug aus einem WRAM-Abzug (128 KB, $7E0000 bei 0); wirft bei zu kurzem Abzug oder einer Kette
// more than 256 actors.
std::vector<Actor> actors_from_wram(evermore::span<const std::uint8_t> wram);
// Non-throwing: true if wram is a full dump and the actor chain has at most 256 actors entirely within WRAM. For
// handoff during a game tick, before it is read as a dump.
bool actor_chain_valid(evermore::span<const std::uint8_t> wram);
ActorView actor_view_from_wram(evermore::span<const std::uint8_t> wram);

}  // namespace evermore

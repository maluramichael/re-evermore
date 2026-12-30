#pragma once
// Figures made of a row of pictures, like the neck of the tar skull: up to nine segments in a slot of their own in
// WRAM. A figure whose character record has bit 0 in +$07 takes one of the ten slots when it comes into view and holds
// its address in +$86 ($8FC458, scene/actors). The animation commands $57 to $59 give the segments their pictures, send
// each one to a place and move them on; with drawing kind 4 they are drawn in place of the figure's own picture.
//
// Slot: +$00 the figure (0 = free), +$02 number of segments, from +$04 on $0E bytes per segment (offsets in the .cpp).
#include <cstddef>
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "sprite/sprite_rom.h"

namespace evermore::segments {

constexpr std::uint16_t kSlotFirst = 0x58AF, kSlotSize = 0x82, kSlotEnd = 0x5DC3;  // the spawner list follows
constexpr std::size_t kHeader = 4, kSegmentSize = 0x0E, kMaxSegments = (kSlotSize - kHeader) / kSegmentSize;

struct Place {
    std::int8_t x = 0, y = 0;  // pixels from the figure
};

struct Segment {
    std::uint32_t picture = 0;  // metasprite, 24 bit pointer
    std::int8_t order = 0;      // added to the sorting key of the figure
    Place at;
};

// The $82 bytes of the slot at address; empty when no slot starts there.
evermore::span<std::uint8_t> slot_at(evermore::span<std::uint8_t> wram, std::uint16_t address);
// Address of the first free slot, cleared and given to the figure ($8FC458 to $8FC475); 0 when all ten are taken.
std::uint16_t take(evermore::span<std::uint8_t> wram, std::uint16_t figure);
// The segments of the slot at address, from the head on; none for an address without a slot.
std::vector<Segment> segments_at(evermore::span<const std::uint8_t> wram, std::uint16_t address);

void set_count(evermore::span<std::uint8_t> slot, std::size_t count);
void set_picture(evermore::span<std::uint8_t> slot, std::size_t segment, std::uint32_t picture);

// Command $59: the segment at the byte offset at of the slot moves to a place, in so many steps per axis.
struct Order {
    std::uint8_t at = 0;
    std::int8_t order = 0;
    std::uint8_t steps_x = 0, steps_y = 0;
    Place to;
};
bool send(evermore::span<std::uint8_t> slot, const Order& o);  // false: outside the slot
// Command $58 ($8FC89A): one step of every segment. Gives the place of the first one, the head.
Place advance(evermore::span<std::uint8_t> slot, const SpriteRom& rom);

}  // namespace evermore::segments

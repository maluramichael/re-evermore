#pragma once
// Position of the icons and the cursor in the ring ($8EB33D, $8EB520). Coordinates in 16 bits as in the original: left
// of the picture they overflow.
#include <cstdint>
#include "core/span.h"

namespace evermore::menu {

struct RingPoint {
    std::uint16_t x = 0, y = 0;
    bool operator==(const RingPoint& o) const { return x == o.x && y == o.y; }
    bool operator!=(const RingPoint& o) const { return !(*this == o); }
};

// Angle at which entry selected of count is at the top (256 = full circle).
std::uint16_t ring_target(int selected, int count);

// Centre of icon index of count in the world. sine: table $8088A3, amplitude $100.
RingPoint ring_icon_point(evermore::span<const std::int16_t, 256> sine, RingPoint center, std::uint16_t radius,
                          std::uint16_t angle, int index, int count);

// Bracket above the selected entry.
RingPoint ring_cursor_point(RingPoint center, std::uint16_t radius);

// World -> screen. (The offset $0BFD/$0BFF is 0 in all ring kinds built.)
RingPoint ring_screen_point(RingPoint world, RingPoint camera);

// $8EB4CD: the icon marked with the first B is drawn only when bit 3 of the frame counter ($0100) is set.
constexpr bool ring_blink_visible(std::uint16_t frame_counter) {
    return (frame_counter & 8) != 0;
}

}  // namespace evermore::menu

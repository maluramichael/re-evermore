#include "menu/ring_geometry.h"

#include <cstdlib>

#include "core/bytes.h"

namespace evermore {
namespace menu {
namespace {

// Die Multiplikation der SNES nimmt von |Sinus| / 2 nur das untere Byte.
unsigned half_magnitude(std::int16_t value) {
    return (static_cast<unsigned>(std::abs(static_cast<int>(value))) >> 1) & 0xFF;
}

}  // namespace

std::uint16_t ring_target(int selected, int count) {
    return count > 0 ? wrap16(selected * 256 / count) : std::uint16_t{0};
}

RingPoint ring_icon_point(evermore::span<const std::int16_t, 256> sine, RingPoint center, std::uint16_t radius,
                          std::uint16_t angle, int index, int count) {
    const unsigned theta = static_cast<unsigned>(angle - ring_target(index, count)) & 0xFFu;
    const std::int16_t s = sine[theta], c = sine[(theta + 64) & 0xFF];
    const int dx = static_cast<int>(radius * half_magnitude(s) >> 7);
    // senkrechter Radius: drei Viertel
    const int dy = static_cast<int>(3 * (radius * half_magnitude(c) >> 8) >> 1);
    return {wrap16(s >= 0 ? center.x - dx : center.x + dx), wrap16(c >= 0 ? center.y - dy : center.y + dy)};
}

RingPoint ring_cursor_point(RingPoint center, std::uint16_t radius) {
    return {center.x, wrap16(center.y - (3 * radius >> 2))};
}

RingPoint ring_screen_point(RingPoint world, RingPoint camera) {
    return {wrap16(world.x - camera.x), wrap16(world.y - camera.y)};
}

}  // namespace menu
}  // namespace evermore

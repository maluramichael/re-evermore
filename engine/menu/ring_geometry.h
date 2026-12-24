#pragma once
// Lage der Symbole und des Cursors im Ring ($8EB33D, $8EB520). Koordinaten in 16 Bit wie im Original: links vom
// Bild laufen sie über.
#include <cstdint>
#include "core/span.h"

namespace evermore {
namespace menu {

struct RingPoint {
    std::uint16_t x = 0, y = 0;
    bool operator==(const RingPoint& o) const { return x == o.x && y == o.y; }
    bool operator!=(const RingPoint& o) const { return !(*this == o); }
};

// Winkel, bei dem Eintrag selected von count oben steht (256 = voller Kreis).
std::uint16_t ring_target(int selected, int count);

// Mitte des Symbols index von count in der Welt. sine: Tabelle $8088A3, Amplitude $100.
RingPoint ring_icon_point(evermore::span<const std::int16_t, 256> sine, RingPoint center, std::uint16_t radius,
                          std::uint16_t angle, int index, int count);

// Klammer über dem gewählten Eintrag.
RingPoint ring_cursor_point(RingPoint center, std::uint16_t radius);

// Welt -> Bildschirm. (Der Versatz $0BFD/$0BFF ist in allen gebauten Ringarten 0.)
RingPoint ring_screen_point(RingPoint world, RingPoint camera);

// $8EB4CD: das mit dem ersten B markierte Symbol wird nur gezeichnet, wenn Bit 3 des Bildzählers ($0100) gesetzt ist.
constexpr bool ring_blink_visible(std::uint16_t frame_counter) {
    return (frame_counter & 8) != 0;
}

}  // namespace menu
}  // namespace evermore

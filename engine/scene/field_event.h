#pragma once
#include <cstdint>

namespace evermore {

// Events triggered by figures during a frame. The scene starts scripts ($8CD241, $8CD232).
struct FieldEvent {
    enum class Kind : std::uint8_t {
        Step,     // Step trigger under the player character ($8FAC62)
        Button,   // B in front of a cell with bit 15 ($8FAC35)
        Talk,     // B in front of a figure with bit 6 in +$68 ($8FAB9E, $8CD232)
        Ring,     // Y opens the boy's ring menu, X opens the dog's ($05A7, $05A9)
        Struck,   // The figure's hit script ($8FC1B0, $8CD232)
        Death,    // The figure's death script ($9084D7, $8CD232)
        Removed,  // A defeated monster leaves the chain ($8FB28F)
        HudHp,    // The figure's HP changed ($8F911A)
        Down,     // The boy or dog has fallen. Reload that figure's palette ($90CDFF).
    };
    Kind kind = Kind::Step;
    std::uint16_t script = 0;  // Script number (trigger list or +$66), figure for Talk/Ring
    std::uint16_t actor = 0;   // Triggering or affected figure (WRAM slot)
};

}  // namespace evermore

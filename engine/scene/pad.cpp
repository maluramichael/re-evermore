#include "scene/pad.h"

namespace evermore {

std::uint16_t KeyRepeat::update(std::uint16_t buttons) {
    const auto held = static_cast<std::uint16_t>(buttons & mask_);
    if (!held) {
        held_prev_ = 0;
        count_ = 15;
        return 0;
    }
    if (held & held_prev_) {
        if (--count_ != 0) return 0;
        count_ = 5;
        return held;
    }
    held_prev_ = held;
    count_ = 15;
    return held;
}

}  // namespace evermore

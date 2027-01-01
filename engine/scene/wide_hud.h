#pragma once

#include "gfx/image.h"
#include "gfx/wide_layout.h"

namespace evermore {

constexpr int kHudTopRow = 192;

struct HudLayers {
    const Image& full;
    const Image& plain;
    WideLayout layout;
};

// Move the health bars, keeping the original picture if a text window crosses the HUD rows.
void move_wide_hud(const HudLayers& im, int inset, int requested_scale, Image& out);

}  // namespace evermore

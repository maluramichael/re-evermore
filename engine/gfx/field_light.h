#pragma once

#include "gfx/image.h"

namespace evermore {

struct FieldLight {
    int x = 0, y = 0;  // In pixels relative to the 256-pixel field viewport.
};

// Shade the composed field, whose viewport is centered in the image at every aspect ratio.
void shade_field(Image& picture, FieldLight light);

}  // namespace evermore

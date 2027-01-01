#include "gfx/field_light.h"

#include <algorithm>

#include "gfx/ppu.h"

namespace evermore {
namespace {

constexpr int kLitRadius = 40;
constexpr int kAmbientRadius = 124;
constexpr int kFullLight = 256;
constexpr int kAmbientLight = 96;
constexpr int kFalloff = kAmbientRadius * kAmbientRadius - kLitRadius * kLitRadius;

std::uint32_t dim(std::uint32_t pixel, int light) {
    const auto scale = static_cast<std::uint32_t>(light);
    const auto rb = (((pixel & 0x00FF00FFu) * scale) >> 8) & 0x00FF00FFu;
    const auto green = (((pixel & 0x0000FF00u) * scale) >> 8) & 0x0000FF00u;
    return (pixel & 0xFF000000u) | rb | green;
}

}  // namespace

void shade_field(Image& picture, FieldLight light) {
    const int center_x = (picture.width - kSnesWidth) / 2 + light.x;
    for (int y = 0; y < picture.height; ++y) {
        const int dy = std::clamp(y - light.y, -kAmbientRadius, kAmbientRadius);
        for (int x = 0; x < picture.width; ++x) {
            const int dx = std::clamp(x - center_x, -kAmbientRadius, kAmbientRadius);
            const int falloff = std::clamp(dx * dx + dy * dy - kLitRadius * kLitRadius, 0, kFalloff);
            if (falloff == 0) continue;
            auto& pixel = picture.at(x, y);
            pixel = dim(pixel, kFullLight - (kFullLight - kAmbientLight) * falloff / kFalloff);
        }
    }
}

}  // namespace evermore

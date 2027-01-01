#include "scene/wide_hud.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace evermore {
namespace {

// Two columns belong to the same box if fewer than this many blank pixels separate them.
constexpr int kHudGap = 12;
// A span wider than a health box (a little over 90 pixels) is a text window.
constexpr int kMaxHudBoxWidth = 130;
// HUD inset from the window edges matches the original (boy from pixel 9, dog through 9 pixels before the right
// edge).
constexpr int kHudMargin = 9;

// Column spans [first, last] for the boxes: columns with HUD pixels, separated by gaps of at least kHudGap.
std::vector<std::pair<int, int>> hud_boxes(const HudLayers& im) {
    std::vector<std::pair<int, int>> boxes;
    for (int x = 0; x < im.full.width; ++x) {
        bool used = false;
        for (int y = kHudTopRow; y < im.full.height && !used; ++y) used = im.full.at(x, y) != im.plain.at(x, y);
        if (!used) continue;
        if (!boxes.empty() && x - boxes.back().second <= kHudGap)
            boxes.back().second = x;
        else
            boxes.emplace_back(x, x);
    }
    return boxes;
}

// A text window extending into the HUD rows joins the two boxes into one span. The HUD stays centered because it
// cannot be separated from the window. A text window above the HUD leaves those upper rows intact.
bool text_window_in_hud(const std::vector<std::pair<int, int>>& boxes) {
    return std::any_of(boxes.begin(), boxes.end(),
                       [](const auto& b) { return b.second - b.first + 1 > kMaxHudBoxWidth; });
}

// Scale with nearest-neighbor sampling so the SNES pixel edges stay sharp.
struct HudPlace {
    int x0, top, width;
};

void paste_hud_box(const HudLayers& im, std::pair<int, int> box, const HudPlace& at, Image& out) {
    const int source_width = box.second - box.first + 1;
    const int rows = im.full.height - kHudTopRow;
    for (int y = at.top; y < out.height; ++y) {
        const int sy = kHudTopRow + (y - at.top) * rows / (out.height - at.top);
        for (int x = 0; x < at.width; ++x) {
            const int sx = box.first + x * source_width / at.width;
            if (im.full.at(sx, sy) != im.plain.at(sx, sy)) out.at(at.x0 + x, y) = im.full.at(sx, sy);
        }
    }
}

// Keep all fragments on each side together when a box has a gap wider than kHudGap.
struct HudSpan {
    int first = kSnesWidth;
    int last = -1;

    int width() const { return last < first ? 0 : last - first + 1; }

    void include(const std::pair<int, int>& box) {
        first = std::min(first, box.first);
        last = std::max(last, box.second);
    }
};

int hud_offset(int travel, int inset) {
    return (travel * inset + kHudCenter / 2) / kHudCenter;
}

}  // namespace

void move_wide_hud(const HudLayers& im, int inset, int requested_scale, Image& out) {
    const auto boxes = hud_boxes(im);
    if (boxes.empty() || text_window_in_hud(boxes)) return;
    HudSpan left;
    HudSpan right;
    for (const auto& box : boxes) {
        HudSpan& side = box.first + box.second < kSnesWidth ? left : right;
        side.include(box);
    }
    const int left_anchor = im.layout.left_border + kHudMargin;
    const int right_anchor = out.width - im.layout.right_border - kHudMargin;
    const int usable = right_anchor - left_anchor;
    const int center_x = im.layout.center_x();
    const int total = left.width() + right.width();
    const int rows = im.full.height - kHudTopRow;
    if (usable < total) return;
    // Leave room for the position control to move both bars even at the largest size that fits.
    const int size_budget = std::max(total, usable - 2 * kHudGap);
    const int scaled_total =
        std::min({size_budget, total * std::clamp(requested_scale, 1, 4), total * out.height / rows});
    const int left_width = left.width() * scaled_total / total;
    const int right_width = right.width() * scaled_total / total;

    const int left_limit = left_anchor + left_width;
    const int right_limit = right_anchor - right_width;
    const int seam = std::clamp(center_x + kSnesWidth / 2, left_limit, right_limit);
    const int left_end = right_width == 0 ? right_limit : seam;
    const int right_start = left_width == 0 ? left_limit : seam;
    const int left_travel = std::clamp(center_x + left.first - left_anchor, 0, left_end - left_limit);
    const int right_travel = std::clamp(right_anchor - (center_x + right.last + 1), 0, right_limit - right_start);
    const int bottom = out.height - rows * scaled_total / total;

    for (int y = kHudTopRow; y < im.full.height; ++y)
        for (int x = 0; x < im.full.width; ++x)
            if (im.full.at(x, y) != im.plain.at(x, y)) out.at(center_x + x, y) = im.plain.at(x, y);
    if (left.width() != 0)
        paste_hud_box(im, {left.first, left.last}, {left_anchor + hud_offset(left_travel, inset), bottom, left_width},
                      out);
    if (right.width() != 0)
        paste_hud_box(im, {right.first, right.last},
                      {right_limit - hud_offset(right_travel, inset), bottom, right_width}, out);
}

}  // namespace evermore

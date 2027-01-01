#include "scene/wide_view.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "gfx/ppu_render.h"
#include "sprite/actor_snes.h"
#include "sprite/sprite_snes.h"

namespace evermore {
namespace {

constexpr std::uint8_t kBg3Layer = 0x04, kObjLayer = 0x10;
// Cull actors farther than this many pixels outside the strip. They would take tile slots from visible actors,
// which caused actors near the edge to disappear.
constexpr int kSpriteMargin = 96;
constexpr int kLoadPasses = 6;  // Without a load budget, this many passes load all blocks into their slots in VRAM
// Two columns belong to the same box if fewer than this many blank pixels separate them.
constexpr int kHudGap = 12;
// A span wider than a health box (a little over 90 pixels) is a text window.
constexpr int kMaxHudBoxWidth = 130;
// HUD inset from the window edges matches the original (boy from pixel 9, dog through 9 pixels before the right
// edge).
constexpr int kHudMargin = 9;

void hide_layers(PpuState& s, std::uint8_t layers) {
    s.regs.tm = static_cast<std::uint8_t>(s.regs.tm & ~layers);
    s.regs.ts = static_cast<std::uint8_t>(s.regs.ts & ~layers);
}

void put_strip(const Image& strip, int shift, const WideLayout& layout, Image& out) {
    const int origin = layout.center_x() + shift;
    const int first = std::max(0, layout.left_border - origin);
    const int end = std::min(strip.width, out.width - layout.right_border - origin);
    for (int y = 0; y < strip.height; ++y)
        for (int x = first; x < end; ++x) out.at(origin + x, y) = strip.at(x, y);
}

// OAM and sprite tiles for one strip: load the frame's actors shifted by shift into fresh slots. The original
// uploads up to 150 points per frame. Here the upload repeats until everything is loaded.
void put_sprites(const WideActors& a, int shift, PpuState& s, const std::vector<SpriteDraw>& first = {}) {
    ActorView view = a.view;
    view.cam_x = static_cast<std::uint16_t>(view.cam_x + shift);
    view.bg1_x = static_cast<std::uint16_t>(view.bg1_x + shift);
    std::vector<Actor> list = a.list;
    if (shift != 0) list.insert(list.end(), a.parked.begin(), a.parked.end());
    std::vector<SpriteDraw> draws = actor_draws(list, view, a.shots);
    if (shift != 0) {
        draws.insert(draws.begin(), a.effects.begin(), a.effects.end());
        for (std::size_t i = 0; i < a.effects.size(); ++i) draws[i].x = static_cast<std::uint16_t>(draws[i].x - shift);
    }
    const auto outside = [](const SpriteDraw& d) {
        const int x = static_cast<std::int16_t>(d.x), y = static_cast<std::int16_t>(d.y);
        return x < -kSpriteMargin || x > kSnesWidth + kSpriteMargin || y < -kSpriteMargin ||
               y > kSnesHeight + kSpriteMargin;
    };
    draws.erase(std::remove_if(draws.begin(), draws.end(), outside), draws.end());
    // HUD portraits precede the display list as in the original.
    draws.insert(draws.begin(), first.begin(), first.end());
    SpriteSnes sprites(a.rom);
    sprites.full_init();
    for (int pass = 0; pass < kLoadPasses; ++pass) {
        sprites.nmi();
        sprites.begin_frame();
        for (const SpriteDraw& d : draws) sprites.compose(d);
        sprites.finalize();
    }
    sprites.nmi();
    sprites.write(s);
}

// Render both sources for moving the HUD to the edges with the same actors in fresh slots. One includes the HUD,
// and one omits BG3 and portraits. Only the HUD differs. Comparing against the original's frame also moved actor
// pixels whose positions differed (#3980).
struct HudImages {
    const Image& full;
    const Image& plain;
};

// Column spans [first, last] for the boxes: columns with HUD pixels, separated by gaps of at least kHudGap.
std::vector<std::pair<int, int>> hud_boxes(const HudImages& im) {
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

// Box placement and the visible map interval.
struct HudPlace {
    int x0, top, scale, left, right;
};

// Move box [first, last] into position.
void paste_hud_box(const HudImages& im, std::pair<int, int> box, const HudPlace& at, Image& out) {
    for (int y = kHudTopRow; y < im.full.height; ++y)
        for (int x = box.first; x <= box.second; ++x) {
            if (im.full.at(x, y) == im.plain.at(x, y)) continue;
            for (int ky = 0; ky < at.scale; ++ky)
                for (int kx = 0; kx < at.scale; ++kx) {
                    const int ox = at.x0 + (x - box.first) * at.scale + kx;
                    const int oy = at.top + (y - kHudTopRow) * at.scale + ky;
                    if (ox >= at.left && ox < at.right && oy >= 0) out.at(ox, oy) = im.full.at(x, y);
                }
        }
}

// Move each HUD box to the edge on its side of center. Use the frame without HUD for the bottom 32 rows of the
// center. Return false if a text window overlaps the HUD.
bool move_hud_to_edges(const HudImages& im, const WideLayout& layout, int scale, Image& out) {
    const std::vector<std::pair<int, int>> boxes = hud_boxes(im);
    if (text_window_in_hud(boxes)) return false;
    for (int y = kHudTopRow; y < im.full.height; ++y)
        for (int x = 0; x < im.full.width; ++x)
            if (im.full.at(x, y) != im.plain.at(x, y)) out.at(layout.center_x() + x, y) = im.plain.at(x, y);
    const int bottom = out.height - (im.full.height - kHudTopRow) * scale;
    const int left_edge = layout.left_border, right_edge = out.width - layout.right_border;
    for (const auto& box : boxes) {
        const bool left = box.first + box.second < kSnesWidth;
        const int x0 = left ? left_edge + kHudMargin : right_edge - kHudMargin - (box.second - box.first + 1) * scale;
        paste_hud_box(im, box, {x0, bottom, scale, left_edge, right_edge}, out);
    }
    return true;
}

}  // namespace

// Render the center without HUD: turn off BG3 (which holds the HUD) and draw actors from their own slots without
// HUD figures.
Image center_without_hud(const PpuState& center, const WideActors& actors, std::uint8_t hidden_layers) {
    PpuState s = center;
    hide_layers(s, kBg3Layer);
    put_sprites(actors, 0, s);
    return render(s, hidden_layers);
}

namespace {

// Draw as many 256-pixel strips on either side of center as the picture needs, using strip(shift).
template <class Strip>
void for_strips(const WideLayout& layout, Strip&& strip) {
    const int lefts = (layout.left + kSnesWidth - 1) / kSnesWidth,
              rights = (layout.right + kSnesWidth - 1) / kSnesWidth;
    for (int i = -lefts; i <= rights; ++i)
        if (i != 0) strip(i * kSnesWidth);
}

void put_strips(const WideRequest& r, Image& out) {
    for_strips(r.layout, [&](int shift) {
        PpuState s = r.center;
        r.map.write_strip(r.field, s, shift);
        if (r.actors)
            put_sprites(*r.actors, shift, s);
        else
            hide_layers(s, kObjLayer);
        put_strip(render(s, r.hidden_layers), shift, r.layout, out);
    });
}

// Frame with HUD at the edges, or nullopt while a text window is open.
std::optional<Image> with_hud_at_edges(const WideRequest& r, const Image& wide) {
    const Image plain = center_without_hud(r.center, *r.actors, r.hidden_layers);
    PpuState s = r.center;
    put_sprites(*r.actors, 0, s, r.actors->hud);
    const Image full = render(s, r.hidden_layers);
    Image edged = wide;
    if (!move_hud_to_edges({full, plain}, r.layout, std::max(1, r.ui_scale), edged)) return std::nullopt;
    return edged;
}

}  // namespace

Image render_wide_flight(const PpuState& center, WideLayout layout, std::uint8_t hidden_layers) {
    Image out(layout.width(), kSnesHeight, 0xFF000000u);
    put_strip(render(center, hidden_layers), 0, layout, out);
    PpuState sides = center;
    hide_layers(sides, kObjLayer);
    for_strips(layout, [&](int shift) { put_strip(render(sides, hidden_layers, shift), shift, layout, out); });
    return out;
}

Image render_wide(const WideRequest& r) {
    Image out(r.layout.width(), kSnesHeight, 0xFF000000u);
    const Image original = render(r.center, r.hidden_layers);
    put_strip(original, 0, r.layout, out);
    put_strips(r, out);
    if (r.hud == WideHud::Edges && r.actors)
        if (std::optional<Image> edged = with_hud_at_edges(r, out)) return std::move(*edged);
    return out;
}

}  // namespace evermore

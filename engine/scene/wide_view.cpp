#include "scene/wide_view.h"

#include <algorithm>
#include <vector>

#include "gfx/ppu_render.h"
#include "scene/wide_hud.h"
#include "sprite/actor_snes.h"
#include "sprite/sprite_snes.h"

namespace evermore {
namespace {

constexpr std::uint8_t kBg3Layer = 0x04, kObjLayer = 0x10;
// Cull actors farther than this many pixels outside the strip. They would take tile slots from visible actors,
// which caused actors near the edge to disappear.
constexpr int kSpriteMargin = 96;
constexpr int kLoadPasses = 6;  // Without a load budget, this many passes load all blocks into their slots in VRAM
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

// Render both layers with fresh sprite slots so actor differences cannot be mistaken for HUD pixels (#3980).
void position_hud(const WideRequest& r, Image& wide) {
    const Image plain = center_without_hud(r.center, *r.actors, r.hidden_layers);
    PpuState s = r.center;
    put_sprites(*r.actors, 0, s, r.actors->hud);
    const Image full = render(s, r.hidden_layers);
    move_wide_hud({full, plain, r.layout.center_x()}, r.hud_inset, r.ui_scale, wide);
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
    if (r.actors && (r.hud_inset != kHudCenter || r.ui_scale > 1)) position_hud(r, out);
    return out;
}

}  // namespace evermore

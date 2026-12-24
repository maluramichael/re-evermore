#include "scene/wide_view.h"

#include <algorithm>
#include <utility>
#include <vector>
#include "re/optional.h"

#include "gfx/ppu_render.h"
#include "sprite/actor_snes.h"
#include "sprite/sprite_snes.h"

namespace evermore {
namespace {

constexpr std::uint8_t kBg3Layer = 0x04, kObjLayer = 0x10;
// Figuren weiter als so viele Pixel außerhalb des Streifens zeichnet der Streifen nicht: sie würden nur Kachelplätze
// belegen und die sichtbaren Figuren verdrängen (Figuren am Rand verschwanden).
constexpr int kSpriteMargin = 96;
constexpr int kLoadPasses = 6;  // ohne Ladebudget: so viele Durchgänge, bis alle Blöcke im VRAM der Plätze stehen
// Zwei Spalten gehören zu einem Kasten, wenn weniger als so viele Pixel dazwischen frei sind.
constexpr int kHudGap = 12;
// Breiter als ein Lebenskasten (gut 90 Pixel) ist ein Textfenster.
constexpr int kMaxHudBoxWidth = 130;
// Abstand des HUD vom Rand des Fensters: wie im Original (Junge ab Pixel 9, Hund bis 9 vor dem rechten Rand).
constexpr int kHudMargin = 9;

void hide_layers(PpuState& s, std::uint8_t layers) {
    s.regs.tm = static_cast<std::uint8_t>(s.regs.tm & ~layers);
    s.regs.ts = static_cast<std::uint8_t>(s.regs.ts & ~layers);
}

// Streifen mit dem Versatz shift (links negativ) ins breite Bild: die Spalten, die dort liegen, aus dem 256 breiten
// Bild des Streifens.
void put_strip(const Image& strip, int shift, int center_x, Image& out) {
    for (int x = 0; x < strip.width; ++x) {
        const int ox = center_x + shift + x;
        if (ox < 0 || ox >= out.width) continue;
        for (int y = 0; y < strip.height; ++y) out.at(ox, y) = strip.at(x, y);
    }
}

// OAM und Sprite-Zeichen eines Streifens: die Figuren des Bildes, um shift verschoben, in frischen Plätzen. Das
// Original lädt höchstens 150 Punkte je Bild; hier läuft der Auftrag so oft, bis alles geladen ist.
void put_sprites(const WideActors& a, int shift, PpuState& s, const std::vector<SpriteDraw>& first = {}) {
    ActorView view = a.view;
    view.cam_x = static_cast<std::uint16_t>(view.cam_x + shift);
    view.bg1_x = static_cast<std::uint16_t>(view.bg1_x + shift);
    std::vector<Actor> list = a.list;
    if (shift != 0) list.insert(list.end(), a.parked.begin(), a.parked.end());
    std::vector<SpriteDraw> draws = actor_draws(list, view, a.shots);
    const auto outside = [](const SpriteDraw& d) {
        const int x = static_cast<std::int16_t>(d.x), y = static_cast<std::int16_t>(d.y);
        return x < -kSpriteMargin || x > kSnesWidth + kSpriteMargin || y < -kSpriteMargin ||
               y > kSnesHeight + kSpriteMargin;
    };
    draws.erase(std::remove_if(draws.begin(), draws.end(), outside), draws.end());
    draws.insert(draws.begin(), first.begin(), first.end());  // die HUD-Köpfe, wie im Original vor der Anzeigeliste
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

// Die Bilder, aus denen das HUD an den Rand wandert, beide mit denselben Figuren aus frischen Plätzen: mit HUD und
// ohne (ohne BG3 und ohne die Köpfe). Sie unterscheiden sich nur im HUD; gegen das Bild des Originals verglichen
// wanderten auch Figurenteile mit, die dort anders liegen (#3980).
struct HudImages {
    const Image& full;
    const Image& plain;
};

// Spaltenbereiche [first, last] der Kästen: Spalten, in denen das HUD Pixel setzt, Lücken ab kHudGap trennen.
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

// Ein Textfenster, das in die HUD-Zeilen ragt, macht aus den beiden Kästen einen breiten: dann lässt sich das HUD nicht
// mehr vom Fenster trennen und bleibt in der Mitte. Ein Textfenster oberhalb des HUD stört nicht: die Zeilen darüber
// bleiben, wie sie sind.
bool text_window_in_hud(const std::vector<std::pair<int, int>>& boxes) {
    return std::any_of(boxes.begin(), boxes.end(),
                       [](const auto& b) { return b.second - b.first + 1 > kMaxHudBoxWidth; });
}

// Wohin ein Kasten kommt: linke Spalte, oberste Zeile und Maßstab (jedes Pixel scale x scale).
struct HudPlace {
    int x0, top, scale;
};

// Ein Kasten [first, last] an seinen Platz.
void paste_hud_box(const HudImages& im, std::pair<int, int> box, const HudPlace& at, Image& out) {
    for (int y = kHudTopRow; y < im.full.height; ++y)
        for (int x = box.first; x <= box.second; ++x) {
            if (im.full.at(x, y) == im.plain.at(x, y)) continue;
            for (int ky = 0; ky < at.scale; ++ky)
                for (int kx = 0; kx < at.scale; ++kx) {
                    const int ox = at.x0 + (x - box.first) * at.scale + kx;
                    const int oy = at.top + (y - kHudTopRow) * at.scale + ky;
                    if (ox >= 0 && ox < out.width && oy >= 0) out.at(ox, oy) = im.full.at(x, y);
                }
        }
}

// HUD an die Ränder: die Kästen (was links der Mitte liegt, an den linken Rand, was rechts liegt, an den rechten); die
// Mitte zeigt in den unteren 32 Zeilen das Bild ohne HUD. false, wenn ein Textfenster ins HUD ragt.
bool move_hud_to_edges(const HudImages& im, const WideLayout& layout, int scale, Image& out) {
    const std::vector<std::pair<int, int>> boxes = hud_boxes(im);
    if (text_window_in_hud(boxes)) return false;
    for (int y = kHudTopRow; y < im.full.height; ++y)
        for (int x = 0; x < im.full.width; ++x)
            if (im.full.at(x, y) != im.plain.at(x, y)) out.at(layout.center_x() + x, y) = im.plain.at(x, y);
    const int bottom = out.height - (im.full.height - kHudTopRow) * scale;
    for (const auto& box : boxes) {
        const bool left = box.first + box.second < kSnesWidth;
        const int x0 = left ? kHudMargin : out.width - kHudMargin - (box.second - box.first + 1) * scale;
        paste_hud_box(im, box, {x0, bottom, scale}, out);
    }
    return true;
}

}  // namespace

// Das Bild der Mitte ohne HUD: BG3 aus (das HUD liegt auf BG3), die Figuren aus den eigenen Plätzen (ohne die
// HUD-Figuren).
Image center_without_hud(const PpuState& center, const WideActors& actors, std::uint8_t hidden_layers) {
    PpuState s = center;
    hide_layers(s, kBg3Layer);
    put_sprites(actors, 0, s);
    return render(s, hidden_layers);
}

namespace {

// Die Streifen links und rechts der Mitte, je 256 Pixel breit, so viele, wie das Bild breit ist: strip(shift).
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
        put_strip(render(s, r.hidden_layers), shift, r.layout.center_x(), out);
    });
}

// Das Bild mit dem HUD an den Rändern; nullopt, solange ein Textfenster offen ist.
re::optional<Image> with_hud_at_edges(const WideRequest& r, const Image& wide) {
    const Image plain = center_without_hud(r.center, *r.actors, r.hidden_layers);
    PpuState s = r.center;
    put_sprites(*r.actors, 0, s, r.actors->hud);
    const Image full = render(s, r.hidden_layers);
    Image edged = wide;
    if (!move_hud_to_edges({full, plain}, r.layout, std::max(1, r.ui_scale), edged)) return re::nullopt;
    return edged;
}

}  // namespace

Image render_wide_flight(const PpuState& center, WideLayout layout, std::uint8_t hidden_layers) {
    Image out(layout.width(), kSnesHeight, 0xFF000000u);
    put_strip(render(center, hidden_layers), 0, layout.center_x(), out);
    PpuState sides = center;
    hide_layers(sides, kObjLayer);
    for_strips(layout,
               [&](int shift) { put_strip(render(sides, hidden_layers, shift), shift, layout.center_x(), out); });
    return out;
}

Image render_wide(const WideRequest& r) {
    Image out(r.layout.width(), kSnesHeight, 0xFF000000u);
    const Image original = render(r.center, r.hidden_layers);
    put_strip(original, 0, r.layout.center_x(), out);
    put_strips(r, out);
    if (r.hud == WideHud::Edges && r.actors)
        if (re::optional<Image> edged = with_hud_at_edges(r, out)) return std::move(*edged);
    return out;
}

}  // namespace evermore

#pragma once
// Widescreen (#3726) shows more of the map to the left and right. The center matches the original frame (256x224
// with HUD, text windows and actors). The same PPU renderer draws the sides as strips of map cells
// (FieldSnes::write_strip), with the frame's color cycles, animations and stamps. Each side strip uses its own set
// of sprite slots (SpriteSnes without an upload budget).
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "gfx/image.h"
#include "gfx/wide_layout.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "sprite/actor.h"
#include "sprite/sprite_snes.h"

namespace evermore {

// First HUD row in the original frame (two boxes at the bottom, 32 rows).
constexpr int kHudTopRow = 192;

// Frame actors for the side strips in their original state.
struct WideActors {
    evermore::span<const std::uint8_t> rom;
    std::vector<Actor> list;
    std::vector<ShotSprite> shots;
    std::vector<Actor> parked;    // Waiting actors (parked_actors), used only outside the center
    std::vector<SpriteDraw> hud;  // HUD portraits (FieldActors::hud_figures), only to move the HUD to the edges
    evermore::span<const SpriteDraw> effects;  // Camera-relative overlays, drawn in the side strips
    ActorView view;                            // Frame camera, adjusted by the strip offset for each strip
};

// Render the center without HUD: turn off BG3 and draw actors from their own slots.
Image center_without_hud(const PpuState& center, const WideActors& actors, std::uint8_t hidden_layers = 0);

// Inputs to render_wide. center is the ready PpuState for the map as drawn by Game::picture. Without actors the
// side strips show only the map and the HUD stays in the center.
struct WideRequest {
    const PpuState& center;
    const FieldSnes& map;
    const Field& field;
    WideLayout layout;
    std::uint8_t hidden_layers = 0;
    const WideActors* actors = nullptr;
    WideHud hud = WideHud::Center;
    int ui_scale = 1;
};

// Output dimensions are request.layout.width() x 224.
Image render_wide(const WideRequest& request);

// Flight (Mode 7, #3843): the plane wraps, so map tiles always extend to both sides. Draw the jet only in the
// center.
Image render_wide_flight(const PpuState& center, WideLayout layout, std::uint8_t hidden_layers = 0);

}  // namespace evermore

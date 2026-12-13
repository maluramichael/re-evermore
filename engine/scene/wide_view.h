#pragma once
// Breitbild (#3726): das Bild einer Karte mit mehr Karte links und rechts. Die Mitte ist genau das Bild des Originals
// (256x224, mit HUD, Textfenstern und Figuren); die Seiten rendert derselbe PPU-Renderer als Streifen aus den Zellen
// der Karte (FieldSnes::write_strip), also mit den Farbzyklen, Animationen und Stempeln des Bildes. Figuren neben der
// Mitte setzt ein eigener Satz Sprite-Plätze je Streifen (SpriteSnes ohne Ladebudget), HUD und Schadenszahlen
// bleiben in der Mitte.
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

// Erste Bildzeile des HUD im Bild des Originals (zwei Kästen unten, 32 Zeilen).
constexpr int kHudTopRow = 192;

// Die Figuren des Bildes für die Streifen, im Zustand des Originals.
struct WideActors {
    evermore::span<const std::uint8_t> rom;
    std::vector<Actor> list;
    std::vector<ShotSprite> shots;
    std::vector<Actor> parked;    // wartende Figuren (parked_actors): nur neben der Mitte
    std::vector<SpriteDraw> hud;  // die Köpfe im HUD (FieldActors::hud_figures): nur für das Verschieben an den Rand
    ActorView view;               // Kamera des Bildes; für einen Streifen um dessen Versatz verschoben
};

// Das Bild der Mitte ohne HUD: BG3 aus, die Figuren aus den eigenen Plätzen.
Image center_without_hud(const PpuState& center, const WideActors& actors, std::uint8_t hidden_layers = 0);

// Was render_wide braucht. center: das fertige PpuState der Karte (wie Game::picture es zeichnet). Ohne actors zeigen
// die Streifen nur die Karte und das HUD bleibt in der Mitte.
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

// Das Bild ist request.layout.width() x 224.
Image render_wide(const WideRequest& request);

// Flug (Mode 7, #3843): die Ebene läuft um, also gibt es links und rechts immer Karte. Jet nur in der Mitte.
Image render_wide_flight(const PpuState& center, WideLayout layout, std::uint8_t hidden_layers = 0);

}  // namespace evermore

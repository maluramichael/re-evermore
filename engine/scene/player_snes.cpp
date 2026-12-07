#include "scene/player_snes.h"

#include <algorithm>

#include "scene/effects.h"
#include "sprite/actor_snes.h"

namespace evermore {

void PlayerSnes::restore(std::span<const std::uint8_t> wram, std::span<const std::uint8_t> vram,
                         std::span<const std::uint8_t> oam) {
    sprites_.restore_from_wram(wram);
    inherit(vram, oam);
}

void PlayerSnes::inherit(std::span<const std::uint8_t> vram, std::span<const std::uint8_t> oam) {
    std::copy(vram.begin(), vram.begin() + static_cast<std::ptrdiff_t>(std::min(vram.size(), sprites_.vram.size())),
              sprites_.vram.begin());
    std::copy(oam.begin(), oam.begin() + static_cast<std::ptrdiff_t>(std::min(oam.size(), sprites_.oam.size())),
              sprites_.oam.begin());
}

void PlayerSnes::begin_frame() {
    sprites_.nmi();
    sprites_.begin_frame();
}

void PlayerSnes::compose(std::span<const std::uint8_t> wram, const ActorView& view, int tiles_left,
                         std::span<const SpriteDraw> effects, bool shots, std::span<const SpriteDraw> numbers) {
    for (const SpriteDraw& d : effects) sprites_.compose(d);
    sprites_.share_budget_with_tiles(static_cast<std::uint16_t>(tiles_left));
    for (const HudFigure& h : FieldActors::hud_figures(wram)) {
        if (!h.visible) continue;
        SpriteDraw d;
        d.x = h.x;
        d.y = h.y;
        d.attr = h.attr;
        d.metasprite = h.metasprite;
        sprites_.compose(d);
    }
    for (const SpriteDraw& d : numbers) sprites_.compose(d);
    const auto list = FieldActors::actors(wram);
    const auto flying = shots ? projectile_sprites(wram) : std::vector<ShotSprite>{};
    for (const SpriteDraw& d : actor_draws(list, view, flying)) sprites_.compose(d);
    sprites_.finalize();
}

void PlayerSnes::compose_menu(std::span<const SpriteDraw> draws) {
    for (const SpriteDraw& d : draws) sprites_.compose(d);
    sprites_.finalize();
}

}  // namespace evermore

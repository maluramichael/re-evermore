// Kamera ($909E98) und die Sichten auf das WRAM-Abbild für die Ausgabe (Figurenliste, Ebenenlage, HUD-Figur); die
// Figurenschleife selbst steht in scene/player.cpp.
#include "scene/player.h"

#include <array>

#include "core/bytes.h"
#include "scene/figure_ram.h"
#include "script/vm.h"

namespace evermore {
namespace {

using figure_ram::in_chain, figure_ram::kChainHead, figure_ram::kMaxActors;

constexpr std::size_t kWramSize = 0x20000, kRamRecords = 0x2000;
constexpr std::size_t kWramControlled = 0x0F44, kWramSecondTarget = 0x143C, kWramView = 0x0059;
constexpr std::size_t kWramCamTarget = 0x00BF, kWramCamFrac = 0x0F3A, kWramCamNear = script::kCamNear,
                      kWramCamWindow = 0x23E9;
constexpr std::size_t kWramViewMax = 0x08F6, kWramCamSpeed = 0x242F, kWramCamForced = 0x242B;
constexpr std::size_t kWramCamLock = 0x0F86, kWramCamLockY = 0x0617, kWramShake = 0x00C5;
constexpr std::size_t kWramPrioFlag = 0x23C1, kWramHighThreshold = 0x23C5, kWramScrollMode = 0x241F;
constexpr std::size_t kWramBg1 = 0x010E, kWramHudFlags = 0x0B29, kWramPartyFlags = 0x2261;
constexpr std::uint16_t kBoy = script::kBoyEntity, kDog = script::kDogEntity;

constexpr std::size_t at(ActorWord w) {
    return static_cast<std::size_t>(w);
}
std::uint16_t w(Bytes wram, std::size_t a) {
    return read_u16(wram, a);
}

CameraRules camera_rules_from_wram(Bytes wram) {
    CameraRules r;
    r.left = w(wram, kWramCamNear);
    r.right = w(wram, kWramCamNear + 2);
    r.top = w(wram, kWramCamNear + 4);
    r.bottom = w(wram, kWramCamNear + 6);
    r.min_x = w(wram, kWramCamWindow);
    r.min_y = w(wram, kWramCamWindow + 2);
    r.max_x = w(wram, kWramCamWindow + 4);
    r.max_y = w(wram, kWramCamWindow + 6);
    r.view_max_x = w(wram, kWramViewMax);
    r.view_max_y = w(wram, kWramViewMax + 2);
    r.speed = w(wram, kWramCamSpeed);
    r.forced_x = w(wram, kWramCamForced);
    r.forced_y = w(wram, kWramCamForced + 2);
    r.lock_flags = w(wram, kWramCamLock);
    r.lock_y = w(wram, kWramCamLockY);
    r.shake_x = static_cast<std::int16_t>(w(wram, kWramShake));
    r.shake_y = static_cast<std::int16_t>(w(wram, kWramShake + 2));
    return r;
}

}  // namespace

void FieldActors::camera(evermore::span<std::uint8_t> wram) {
    if (!error_.empty() || wram.size() < kWramSize) return;
    wram_ = wram;
    follow_camera();
    wram_ = {};
}

void FieldActors::follow_camera() {
    std::array<std::array<std::uint16_t, 2>, 2> targets{};
    std::size_t n = 0;
    for (const std::uint16_t a : {r16(kWramControlled), r16(kWramSecondTarget)}) {
        if (a == 0 || !in_chain(wram_, a)) continue;
        targets[n++] = {r16(a + at(ActorWord::X)), r16(a + at(ActorWord::Y))};
    }
    CameraFollow camera;
    camera.x = r16(kWramCamTarget);
    camera.y = r16(kWramCamTarget + 2);
    camera.frac = r16(kWramCamFrac);
    const auto v = camera.step(camera_rules_from_wram(wram_), evermore::span(targets.data(), n));
    w16(kWramCamTarget, camera.x);
    w16(kWramCamTarget + 2, camera.y);
    w16(kWramCamFrac, camera.frac);
    w16(kWramView, v[0]);
    w16(kWramView + 2, v[1]);
    // $2401-$2407: Ränder des Ausschnitts für Figuren und Auslöser
    w16(script::kCamView, camera.x);
    w16(script::kCamView + 2, wrap16(camera.x + 0x100));
    w16(script::kCamView + 4, camera.y);
    w16(script::kCamView + 6, wrap16(camera.y + 0xE0));
}

std::uint16_t FieldActors::camera_x(Bytes wram) {
    return w(wram, kWramView);
}

std::uint16_t FieldActors::camera_y(Bytes wram) {
    return w(wram, kWramView + 2);
}

std::vector<Actor> FieldActors::actors(Bytes wram) {
    std::vector<Actor> out;
    const std::uint16_t prio = w(wram, kWramPrioFlag);
    if (wram.size() < kWramSize) return out;
    // Eine Kette ohne Ende hat run_chain schon als Fehler gemeldet; gezeigt werden höchstens 256 Figuren.
    for (std::uint16_t e = w(wram, kChainHead); e != 0 && out.size() < kMaxActors; e = w(wram, e + at(ActorWord::Next)))
        out.push_back(actor_in_wram(wram, e, prio));
    return out;
}

ActorView FieldActors::view(Bytes wram) {
    ActorView v;
    v.scroll_mode = w(wram, kWramScrollMode);
    v.bg1_x = w(wram, kWramBg1);
    v.bg1_y = w(wram, kWramBg1 + 2);
    v.high_threshold = w(wram, kWramHighThreshold);
    v.cam_x = camera_x(wram);
    v.cam_y = camera_y(wram);
    return v;
}

// $8FC5CD-$8FC657: Figuren im HUD, Lage aus dem HUD-Platz der Figur (+$8E zeigt auf Spalte und Zeile), der Junge
// zwei Spalten links davon, der Hund zehn rechts. Sein Bit in $2261 blendet die Figur aus.
std::array<HudFigure, 2> FieldActors::hud_figures(Bytes wram) {
    std::array<HudFigure, 2> out{};
    if (w(wram, script::kMainLoads) == 0 || !(w(wram, kWramHudFlags) & 1)) return out;
    struct Side {
        std::uint16_t figure, hidden_bit;
        int columns;
    };
    constexpr std::array<Side, 2> kSides = {{{kBoy, 2, -2}, {kDog, 1, 10}}};
    for (std::size_t i = 0; i < kSides.size(); ++i) {
        const Side& side = kSides[i];
        if (!in_chain(wram, side.figure) || (w(wram, kWramPartyFlags) & side.hidden_bit)) continue;
        const auto word = [&](ActorWord f) { return w(wram, side.figure + at(f)); };
        const std::size_t slot = word(ActorWord::HudSlot);
        if (slot + 3 >= kRamRecords) continue;
        HudFigure& h = out[i];
        h.visible = true;
        h.metasprite = word(ActorWord::HudSprite) | static_cast<std::uint32_t>(word(ActorWord::HudSpriteBank) & 0xFF)
                                                        << 16;
        h.x = wrap16((w(wram, slot) + side.columns) * 8);
        const std::uint16_t row = wrap16(w(wram, slot + 2) * 8);
        // SEP #$21: 8 Bit abziehen mit gesetztem Übertrag, das obere Byte bleibt.
        h.y = wrap16((row & 0xFF00) | ((row - w(wram, script::kBg3Scroll)) & 0xFF));
        h.attr = static_cast<std::uint8_t>(word(ActorWord::Attributes) | 0x30);
    }
    return out;
}

// $8EE455: one step of the animation block $0DED, whose only command ($63, $908D32) draws the coin of the currency at
// a fixed place in color row 2 ($90CEB5). The block itself is not kept.
HudFigure FieldActors::purse_coin(Bytes wram) {
    const std::uint32_t coin = coin_sprite(wram);
    if (w(wram, script::kPurseShown) == 0 || coin == 0) return {};
    return {true, coin, kPurseCoinX, kPurseCoinY, 0x34};
}
std::array<HudFigure, 3> FieldActors::hud_draws(Bytes wram) {
    const std::array<HudFigure, 2> party = hud_figures(wram);
    return {purse_coin(wram), party[0], party[1]};
}

std::uint32_t FieldActors::coin_sprite(Bytes wram) {
    const std::size_t currency = wram[script::kCurrency] / 3u;
    return currency < kCoinSprites.size() ? kCoinSprites[currency] : 0;
}

}  // namespace evermore

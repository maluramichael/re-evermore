#include "scene/title_script_actors.h"

#include <format>

namespace evermore {

using script::Vm;

namespace {
constexpr std::uint32_t kFxTypes = 0x90D9A9, kFxBank = 0x900000;
constexpr std::uint16_t kFxLightning = 0xDB19;  // Satz des Blitzes, Verteiler $0C -> $90DD49
}  // namespace

TitleActors::TitleActors(Bytes rom, Field& field) : engine_(rom) {
    engine_.grid = [&field] {
        return CollisionGrid{field.room().width, field.room().height, field.cells, field.room().stamps,
                             field.record_base()};
    };
}

void TitleActors::reset(Vm& vm, std::span<const std::uint16_t> obj_cgram) {
    engine_.reset_new(vm);
    // Zähler nach dem ersten Durchlauf der Karte (WRAM-Abzug von Bild 507): Junge und Hund aktiv, Grenze 6, ein
    // Durchlauf ohne Verzug. Den Kartenlader dahinter baut die Titelszene nicht Schritt für Schritt nach.
    constexpr std::uint16_t kActiveCount = 0x1072, kNpcCount = 0x1076, kActiveLimit = 0x1078;
    constexpr std::uint16_t kLagPasses = 0x107C, kSmoothPasses = 0x107E, kSpawnLevel = 0x23DB, kSpawnField40 = 0x23DD;
    constexpr std::uint16_t kPalBuffer = 0x6187;
    vm.w16(kActiveCount, 2);
    vm.w16(kNpcCount, 2);
    vm.w16(kActiveLimit, 6);
    vm.w16(kLagPasses, 0);
    vm.w16(kSmoothPasses, 0);
    vm.w16(kSpawnLevel, 0xFFFF);
    vm.w16(kSpawnField40, 0xFFFF);
    for (std::size_t i = 0; i < obj_cgram.size() && i < 128; ++i)
        vm.w16(static_cast<std::uint16_t>(kPalBuffer + 2 * (128 + i)), obj_cgram[i]);
    bolts_.clear();
}

void TitleActors::install(Vm& vm) {
    install_actor_ops(vm, engine_);
    vm.set_op(0xC0, [](Vm&) { return true; });  // Junge und Hund anhalten ($8CDF0E): außerhalb des Bildes
    vm.set_op(0xB5, [this](Vm& v) {             // Blitz ($8CEC1C)
        spawn_bolt(v);
        return true;
    });
}

void TitleActors::spawn_bolt(Vm& vm) {
    // $8CEC1C: acht Ausdrücke; Typ, Figur, Start (x, y, Höhe), Ziel (x, y), Lebensdauer.
    std::uint16_t p[8];
    for (std::uint16_t& v : p) v = vm.expr();
    const SpriteRom& rom = engine_.rom();
    const std::uint16_t type = rom.word(kFxTypes + p[0]);
    if (type != kFxLightning) return vm.fail(std::format("Effekt-Typ ${:04X} ($90DCE3) nicht nachgebaut", type));
    const auto r = [&](unsigned off) { return rom.word(kFxBank | static_cast<std::uint16_t>(type + off)); };
    if (r(0x00) != 0 || r(0x0A) != 0x000C) return vm.fail("Blitzsatz $90:DB19 unerwartet");
    TitleBolt b;
    b.owner = p[1];
    b.x = p[2];
    b.y = p[3];
    b.target_x = p[5];
    b.target_y = p[6];
    b.life = static_cast<std::int16_t>(p[7]);
    const int row = r(0x02) ? engine_.fx_palette(vm, r(0x02))
                            : static_cast<int>((vm.r16(p[1] + actors::w(ActorWord::Attributes)) >> 1) & 7);
    if (row < 0) return;
    b.palette = static_cast<std::uint8_t>(row);
    bolts_.spawn(b);
}

void TitleActors::tick(Vm& vm, int frames) {
    bolt_draws.clear();
    engine_.tick_standing(vm, frames);
    bolts_.tick(engine_.rom(), vm, vm.r16(script::kScrollX), vm.r16(script::kScrollY), bolt_draws);
}

}  // namespace evermore

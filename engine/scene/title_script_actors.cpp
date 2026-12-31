#include "scene/title_script_actors.h"

namespace evermore {

using script::Vm;

TitleActors::TitleActors(Bytes rom, Field& field) : engine_(rom) {
    engine_.grid = [&field] {
        return CollisionGrid{field.room().width, field.room().height, field.cells, field.room().stamps,
                             field.record_base()};
    };
}

void TitleActors::reset(Vm& vm, evermore::span<const std::uint16_t> obj_cgram) {
    engine_.reset_new(vm);
    // Counters after the map's first pass (WRAM dump from frame 507): boy and dog active, limit 6, one pass without
    // delay. $23DB/$23DD = $FFFF as in the map loader ($908F24). The title scene sets the result without replaying
    // the loader.
    using namespace actors;
    vm.w16(kActiveCount, 2);
    vm.w16(kNpcCount2, 2);
    vm.w16(kActiveLimit, 6);
    vm.w16(kLagPasses, 0);
    vm.w16(kSmoothPasses, 0);
    vm.w16(kSpawnLevel, 0xFFFF);
    vm.w16(kSpawnField40, 0xFFFF);
    for (std::size_t i = 0; i < obj_cgram.size() && i < 128; ++i)
        vm.w16(static_cast<std::uint16_t>(kPalBuffer + 2 * (128 + i)), obj_cgram[i]);
}

void TitleActors::install(Vm& vm) {
    install_actor_ops(vm, engine_);
    vm.set_op(0xC0, [](Vm&) { return true; });  // Stop the boy and dog ($8CDF0E): both are offscreen
}

void TitleActors::tick(Vm& vm, int frames) {
    engine_.tick_standing(vm, frames);
    // The title scene plays no animation sounds ($2E). If one occurs, count it rather than queueing it.
    if (!engine_.figure_pass().take_sounds().empty()) engine_.figure_pass().note("Animationsklang im Titel ($2E)");
}

}  // namespace evermore

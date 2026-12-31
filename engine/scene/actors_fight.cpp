// What the script of a fight does to a figure directly: damage ($92, $93) and a push ($B9).
#include <optional>

#include "scene/actors.h"
#include "scene/fight.h"

namespace evermore {

using script::u16;
using script::Vm;
using namespace actors;

namespace {

constexpr std::uint16_t kState = w(ActorWord::State), kX = w(ActorWord::X), kY = w(ActorWord::Y);
constexpr std::uint16_t kStateNoScriptDamage = 0x1000, kStateNoScriptMove = 0x0008, kStateNoCollision = 0x0800;
// Switches a script sets for its next $92; the command clears the one it uses.
constexpr std::uint16_t kNoReaction = 0x23D5, kCountDefense = 0x23D7;
constexpr std::uint16_t kPushed = 0x23E3;  // result of $B9: 1 the figure stands where it should, 0 it was held up

}  // namespace

// $8CE831: figure, amount. $23D5 is cleared before the operands are read and switches off the reaction, the defence is
// not counted then. $23D7 stays set while the figure takes no damage.
void ActorEngine::damage_figure(Vm& vm) {
    ScriptDamage damage;
    damage.reacts = vm.r16(kNoReaction) == 0;
    vm.w16(kNoReaction, 0);
    const std::uint16_t e = vm.expr();
    damage.amount = vm.expr();
    if (vm.r16(e + w(ActorWord::Hp)) == 0 || (vm.r16(e + kState) & kStateNoScriptDamage)) return;
    if (damage.reacts && vm.r16(kCountDefense) != 0) {
        vm.w16(kCountDefense, 0);
        damage.defended = true;
    }
    Fight(vm.mem, rom_, pass_.combat_rom()).hurt(e, damage);
}

// $8CE887: figure, amount. No number and no reaction, and unlike $92 it asks neither for the state of the figure nor
// for $23D5 and $23D7. The scripts end figures with it (15000 HP).
void ActorEngine::kill_figure(Vm& vm) {
    ScriptDamage damage;
    damage.reacts = damage.number = false;
    const std::uint16_t e = vm.expr();
    damage.amount = vm.expr();
    if (vm.r16(e + w(ActorWord::Hp)) != 0) Fight(vm.mem, rom_, pass_.combat_rom()).hurt(e, damage);
}

// $8CE441: figure, dx, dy in pixels.
void ActorEngine::push_figure(Vm& vm) {
    const std::uint16_t e = vm.expr(), dx = vm.expr(), dy = vm.expr();
    const auto push = [&] {
        if (dx == 0 && dy == 0) return true;
        const std::uint16_t state = vm.r16(e + kState);
        if (state & kStateNoScriptMove) return false;
        vm.w16(e + kState, u16(state & ~kStateNoCollision));  // stays off, also when the way is blocked
        const std::uint16_t x = u16(vm.r16(e + kX) + dx), y = u16(vm.r16(e + kY) + dy);
        const std::optional<std::uint16_t> level = pass_.free_level(vm.mem, grid ? grid() : CollisionGrid{}, {e, x, y});
        if (!pass_.error().empty()) vm.fail("$B9: " + pass_.error());
        if (!level) return false;
        set_position(vm, e, *level, x, y);
        return true;
    };
    vm.w16(kPushed, push() ? 1 : 0);
}

void install_fight_ops(Vm& vm, ActorEngine& engine) {
    vm.set_op(0x92, [&engine](Vm& v) {
        engine.damage_figure(v);
        return true;
    });
    vm.set_op(0x93, [&engine](Vm& v) {
        engine.kill_figure(v);
        return true;
    });
    vm.set_op(0xB9, [&engine](Vm& v) {
        engine.push_figure(v);
        return true;
    });
}

}  // namespace evermore

// What the script of a fight does to a figure directly: damage ($92).
#include "scene/actors.h"
#include "scene/fight.h"

namespace evermore {

using script::u16;
using script::Vm;
using namespace actors;

namespace {

constexpr std::uint16_t kState = w(ActorWord::State);
constexpr std::uint16_t kStateNoScriptDamage = 0x1000;
// Switches a script sets for its next $92; the command clears the one it uses.
constexpr std::uint16_t kNoReaction = 0x23D5, kCountDefense = 0x23D7;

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

void install_fight_ops(Vm& vm, ActorEngine& engine) {
    vm.set_op(0x92, [&engine](Vm& v) {
        engine.damage_figure(v);
        return true;
    });
}

}  // namespace evermore

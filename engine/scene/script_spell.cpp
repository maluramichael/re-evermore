#include "scene/script_spell.h"

#include <cstddef>
#include <cstdint>

#include "scene/effect_script.h"
#include "script/text_box.h"

namespace evermore {
namespace {

using script::u16;
using script::Vm;

constexpr std::uint16_t kAcidRain = 0x00, kFlash = 0x02, kStorm = 0x28;
// By the number of the spell: the offset of its script in the table of all effect scripts, and its name in bank $C5.
constexpr std::uint32_t kSpellScripts = 0xC505FD, kSpellNames = 0xC5062B, kTextBank = 0xC50000;

// $91ACF7: three quarters of the strength are sure, up to the last quarter is luck; all targets share it.
std::uint16_t draw_strength(Vm& vm, std::uint16_t strength, std::size_t targets) {
    const auto most = static_cast<std::uint16_t>(u16(2 * (strength + strength / 4)) / (targets + 1));
    const std::uint16_t luck = most / 4;
    return u16(most - luck + (std::uint32_t{luck} * vm.rand(true) >> 16));
}

}  // namespace

bool cast_script_spell(Vm& vm, const script::ScriptHost::SpellCast& cast) {
    if (cast.spell != kAcidRain && cast.spell != kFlash && cast.spell != kStorm) return false;
    const bool slot_per_target = cast.spell == kFlash;  // $8CD4C9, there also for $16
    if ((slot_per_target ? free_spell_slot(vm.mem) : free_effect_slot(vm.mem)) == 0) return true;
    const SpellEffect effect{vm.rom16(kSpellScripts + cast.spell), cast.caster,
                             draw_strength(vm, cast.strength, cast.targets.size())};
    std::size_t started = 1;
    if (slot_per_target)
        started = start_spell_effects(vm, effect, cast.targets);
    else
        start_shared_effect(vm, effect, cast.targets);
    // Every slot shows the name, so two targets of Flash show it twice in a row.
    for (; started > 0; --started) script::append_message(vm.mem, kTextBank | vm.rom16(kSpellNames + cast.spell));
    return true;
}

}  // namespace evermore

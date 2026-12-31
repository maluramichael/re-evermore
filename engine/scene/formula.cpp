#include "scene/formula.h"

#include "menu/ring_lists.h"
#include "scene/built_message.h"
#include "scene/effect_script.h"
#include "script/text_box.h"

namespace evermore {
namespace {

using actors::w;
using script::u16;
using script::Vm;

constexpr std::uint16_t kFlash = 0x1E, kFlashScript = 0x06;
constexpr std::uint16_t kManyEnemies = 0x2010;  // enemies, one or up to three at once
constexpr std::uint16_t kCastingAnimation = 0x477E;
constexpr std::uint16_t kStateNoControl = 0x0040;

constexpr std::uint16_t kIngredientsUsed = 0x2FDE;  // a byte per ingredient, counted since the start of the game
constexpr std::uint32_t kPracticePerCast = 0xC50202, kLevelFactors = 0xC5020B;  // a byte per level
constexpr std::uint32_t kFormulaPower = 0xC504D1;
constexpr std::uint16_t kFullPractice = 100, kLevels = 10;

std::uint8_t rom_byte(const Vm& vm, std::uint32_t snes) {
    return static_cast<std::uint8_t>(vm.rom16(snes));
}

// $91CBB7: half of the strength is sure, up to the other half is luck; all targets share it.
std::uint16_t draw_strength(Vm& vm, std::uint16_t formula, std::size_t targets) {
    const std::uint8_t factor = rom_byte(vm, kLevelFactors + vm.r16(u16(kFormulaLevels + formula)));
    const auto strength = static_cast<std::uint16_t>(factor * rom_byte(vm, kFormulaPower + formula) / (targets + 1));
    const std::uint16_t luck = strength / 2;
    return u16(strength - luck + (std::uint32_t{luck} * vm.rand(true) >> 16));
}

// $91CC23: a formula gets better with every cast, on the last level its practice stands still.
void practise(Vm& vm, ActorEngine& actors, std::uint16_t formula) {
    const std::uint16_t level_at = u16(kFormulaLevels + formula), practice_at = u16(kFormulaPractice + formula);
    const std::uint16_t level = vm.r16(level_at);
    const std::uint16_t practice = u16(vm.r16(practice_at) + rom_byte(vm, kPracticePerCast + level));
    if (practice < kFullPractice) return vm.w16(practice_at, practice);
    if (level + 1 == kLevels) return;
    vm.w16(level_at, u16(level + 1));
    vm.w16(practice_at, 0);
    if (const combat::CombatRom* tables = actors.figure_pass().combat_rom())
        formula_level_message(vm.mem, *tables, formula, u16(level + 1));
}

void take_ingredients(Vm& vm, const menu::FormulaCost& cost) {  // $91CCA9
    for (std::size_t i = 0; i < cost.ingredient.size(); ++i) {
        std::uint8_t& used = vm.mem[std::size_t{kIngredientsUsed} + cost.ingredient[i]];
        std::uint8_t& left = vm.mem[menu::kIngredients + cost.ingredient[i]];
        used = static_cast<std::uint8_t>(used + cost.amount[i]);
        left = static_cast<std::uint8_t>(left - cost.amount[i]);
    }
}

}  // namespace

std::optional<FormulaUse> formula_use(std::uint16_t formula) {
    if (formula != kFlash) return std::nullopt;
    return FormulaUse{kFlash, kManyEnemies, kFlashScript};
}

void cast_formula(Vm& vm, ActorEngine& actors, const FormulaUse& use, const menu::FormulaCost& cost,
                  std::uint16_t caster, const std::vector<std::uint16_t>& targets) {
    const std::uint16_t strength = draw_strength(vm, use.formula, targets.size());
    practise(vm, actors, use.formula);
    take_ingredients(vm, cost);
    vm.w16(u16(caster + w(ActorWord::Behaviour)), 0);  // $91CDD1
    vm.w16(u16(caster + w(ActorWord::State)), vm.r16(u16(caster + w(ActorWord::State))) | kStateNoControl);
    actors.set_animation(vm, caster, kCastingAnimation);
    start_spell_effects(vm, use.script, caster, targets, strength);
}

}  // namespace evermore

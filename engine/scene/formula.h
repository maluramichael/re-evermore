#pragma once
// Casting a formula from the ring menu ($8EA777: a routine per formula): ingredients, strength and practice, the caster
// and the effect scripts on the targets (scene/effect_script). Built is Flash ($8E890C).
// Derivation: docs/slice/ringmenue.md, "Casting a formula".
#include <cstdint>
#include <optional>
#include <vector>

#include "menu/ring_rom.h"
#include "scene/actors.h"
#include "script/vm.h"

namespace evermore {

struct FormulaUse {
    std::uint16_t formula = 0;      // parameter of its ring entry, twice its number
    std::uint16_t target_mode = 0;  // FieldTarget
    std::uint16_t script = 0;       // byte offset in the script table $9180A6
};
// Nothing for a formula that is not built.
std::optional<FormulaUse> formula_use(std::uint16_t formula);

inline constexpr std::uint16_t kIngredientsUsed = 0x2FDE;  // a byte per ingredient, counted since the start of the game

// Practice of every formula in WRAM, a word at + formula: its level from 0 to 9 and the way to the next one in percent.
inline constexpr std::uint16_t kFormulaLevels = 0x2F98, kFormulaPractice = 0x2F52;

// $8E8945: takes the ingredients (cost) and starts the effect at every target, each in a slot of its own. Whether there
// are ingredients (menu::formula_uses) and a free slot (free_spell_slot) is asked before the target is chosen.
struct FormulaCast {
    menu::FormulaCost cost;
    std::uint16_t caster = 0;
    std::vector<std::uint16_t> targets;
};
void cast_formula(script::Vm& vm, ActorEngine& actors, const FormulaUse& use, const FormulaCast& cast);

}  // namespace evermore

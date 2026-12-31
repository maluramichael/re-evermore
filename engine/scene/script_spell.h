#pragma once
// A spell that a script casts (commands $AC and $9E, $8CD4B8): its strength, its name on screen and the effect script
// on its targets (scene/effect_script). Built are $00 Acid Rain, $02 Flash and $28 Storm.
// Derivation: docs/slice/thraxx.md.
#include "script/host.h"
#include "script/vm.h"

namespace evermore {

// False for a spell that is not built. With no free slot nothing is cast.
bool cast_script_spell(script::Vm& vm, const script::ScriptHost::SpellCast& cast);

}  // namespace evermore

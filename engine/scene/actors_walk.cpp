// Movement commands for event scripts ($8CDE11-$8CDEAD) and WAIT_DEST for a figure ($8CD636), using control blocks
// (scene/steering). All six read the figure first ($8CF08F), then the target: $6C/$6E tiles (byte * 8), $6D/$6F cell
// offsets (expression * 16 added to the figure's position), and $73/$9D pixels (expressions). $6E, $6F, and $73 move
// directly ($8FAA84); $6C, $6D, and $9D follow a found path ($8FAA33).
#include "scene/actors.h"

namespace evermore {

using script::u16;
using script::Vm;

namespace {

enum class Target : std::uint8_t { Tiles, Cells, Pixels };

// $8CDE8F: a side character without +$2A does not move; otherwise use $8FAA84 (direct) or $8FAA33 (path).
void walk(Vm& v, ActorEngine& a, Target target, bool direct) {
    const std::uint16_t e = v.expr();
    std::uint16_t x = 0, y = 0;
    if (target == Target::Tiles) {
        x = u16(v.fetch8() << 3);
        y = u16(v.fetch8() << 3);
    } else {
        x = v.expr();
        y = v.expr();
    }
    if (target == Target::Cells) {
        x = u16((x << 4) + v.r16(e + actors::w(ActorWord::X)));
        y = u16((y << 4) + v.r16(e + actors::w(ActorWord::Y)));
    }
    if (e < actors::kBoy && v.r16(e + actors::w(ActorWord::Hp)) == 0) return;
    a.walk_to(v, e, x, y, direct);
}

}  // namespace

void install_walk_ops(Vm& vm, ActorEngine& engine) {
    ActorEngine* a = &engine;
    struct Walk {
        std::uint8_t op;
        Target target;
        bool direct;
    };
    constexpr Walk kWalks[] = {{0x6C, Target::Tiles, false}, {0x6D, Target::Cells, false},
                               {0x6E, Target::Tiles, true},  {0x6F, Target::Cells, true},
                               {0x73, Target::Pixels, true}, {0x9D, Target::Pixels, false}};
    for (const Walk& k : kWalks) {
        vm.set_op(k.op, [a, k](Vm& v) {
            walk(v, *a, k.target, k.direct);
            return true;
        });
    }
    vm.wait_figure = [a](Vm& v, std::uint16_t e) { return a->wait_bits(v, e); };
}

}  // namespace evermore

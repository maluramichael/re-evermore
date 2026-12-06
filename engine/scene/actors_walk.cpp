// Laufbefehle der Ereignisskripte ($8CDE11-$8CDEAD) und WAIT_DEST auf eine Figur ($8CD636), über die Steuerblöcke
// (scene/steering). Alle sechs lesen zuerst die Figur ($8CF08F), dann das Ziel: $6C/$6E Kacheln (Byte * 8),
// $6D/$6F Abstand in Zellen (Ausdruck * 16 zur Lage der Figur), $73/$9D Pixel (Ausdrücke). $6E, $6F und $73 gehen
// geradewegs ($8FAA84), $6C, $6D und $9D über die Spur ($8FAA33, nicht nachgebaut).
#include "scene/actors.h"

namespace evermore {

using script::u16;
using script::Vm;

namespace {

enum class Target : std::uint8_t { Tiles, Cells, Pixels };

// $8CDE8F: eine Nebenfigur ohne +$2A geht nicht; sonst $8FAA84 (geradewegs) oder $8FAA33 (Spur).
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
    if (!direct) return v.fail("Lauf entlang der Spur ($8FAA33) ohne Nachbau");
    a.walk_to(v, e, x, y);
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

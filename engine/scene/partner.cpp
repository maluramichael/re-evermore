// The dog as companion ($8FD03D, type 6): the target of his trail (+$98) is the boy; depending on trail length he runs,
// walks, or sprints ($8FD169); with a target in sight he fights ($8FD07F), otherwise he rests: stands, looks around, or
// a few steps ($8FD0A1). Without KP he lies down and only catches up when the boy is far away ($8FD236). With L
// or R he sniffs ($8FCFAD).
#include "scene/figure_ram.h"
#include "scene/steering.h"

#include "core/bytes.h"
#include "scene/actors.h"
#include "script/vm.h"

namespace evermore {
namespace {

using figure_ram::kOldFlags;
constexpr std::size_t kNarrow = 0x23C3;  // nonzero: short following distances
constexpr std::size_t kLimits = 0x146C;  // four words: far, walk, start walking, near (in cells)
constexpr std::size_t kSight = 0x0B0D;   // dog's sight range for targets
constexpr std::size_t kForcedTarget = 0x1451;
// $1445-$144F: equipment action entries ($8F9441).
constexpr std::size_t kActStand = 0x1445, kActWalk = 0x1447, kActDown = 0x1449, kActRest = 0x144B, kActStep = 0x144D;
constexpr std::uint16_t kPadShoulder = 0x0030;
constexpr std::uint16_t kTargetState = 0x0100, kTargetMask = 0x4106, kTargetHidden = 0x0040;
constexpr std::uint16_t kTargetListed = 0x0300;                // active or waiting
constexpr std::uint16_t kFound = 0x0020, kPointPath = 0x1000;  // $3C12: Weg steht; Block aus $8F9855
constexpr std::size_t kFlagsAt = 0x3C12;
// +$78 des Hundes
constexpr std::uint16_t kRun = 1, kWalk = 2, kDown = 0x0A, kRest = 0x0B, kStep = 0x0C, kTurn = 0x0D;

// Following distances in cells: far, walk, start walking, near ($8FD169, without KP $8FD236); separate values in tight
// spaces ($23C3).
struct Limits {
    std::uint16_t far, walking, start, near;
};
constexpr Limits kNarrowLimits{4, 3, 3, 1}, kWideLimits{10, 6, 8, 3}, kDownLimits{13, 10, 8, 4};

struct Dog {
    FieldActors& actors;
    ActorBlock& block;
    ControlBlocks& control;
    FigureRef& figure;
    std::uint16_t x;  // Spur +$98

    std::uint16_t r16(std::size_t at) const { return read_u16(actors.wram(), at); }
    void w16(std::size_t at, std::uint16_t v) { write_u16(actors.wram(), at, v); }
    std::uint16_t state() const { return block.get(ActorWord::Behaviour); }
    void state(std::uint16_t v) { block.set(ActorWord::Behaviour, v); }
    std::uint16_t random(bool& carry) { return script::random_step(actors.wram(), carry); }
};

// $8FD20A (run, free +$6A) or $8FD222 (walk): start moving again; steering uses block 0 here.
void set_off(Dog& d, std::uint16_t mode) {
    if (mode == kRun) d.control.release(d.figure);
    d.state(mode);
    d.block.set(ActorWord::Target, 0);
    d.control.steer(d.figure, 0);
    if (mode == kRun) return d.actors.run_script(d.block);
    d.actors.walk(d.block);
}

// $8FD1A0: true if the dog follows the trail this tick; wide distances apply outside tight spaces.
bool follow(Dog& d, const Limits& wide) {
    const auto [far, walking, start, near] = d.r16(kNarrow) != 0 ? kNarrowLimits : wide;
    d.w16(kLimits, far);
    d.w16(kLimits + 2, walking);
    d.w16(kLimits + 4, start);
    d.w16(kLimits + 6, near);
    const auto length = [&](std::uint16_t limit) {
        return d.control.trail_length(d.x, static_cast<std::uint8_t>(limit));
    };
    if (d.state() == kRun) {
        if (length(near).within) return false;
        d.control.steer(d.figure, d.x);
        d.actors.run_script(d.block);
        return true;
    }
    const ControlBlocks::TrailLength t = length(far);
    const bool walks = d.state() == kWalk;
    if (!t.within) {
        set_off(d, kRun);
        return true;
    }
    if (!walks) {
        if (t.cells < start) return false;
        set_off(d, kWalk);
        return true;
    }
    if (t.cells >= walking) {
        d.control.steer(d.figure, d.x);
    } else if (t.cells >= near && !(d.r16(kOldFlags) & 1)) {
        d.control.follow_trail(d.figure, d.x);
    } else {
        return false;
    }
    d.actors.walk(d.block);
    return true;
}

// $8FD7D9: if e is attackable and closer than reach to character from on both axes, return that distance.
bool reachable(Dog& d, std::uint16_t e, std::uint16_t from, std::uint16_t reach, Engagement& out) {
    const auto word = [&](std::uint16_t figure, ActorWord f) { return d.r16(figure + static_cast<std::size_t>(f)); };
    if (word(e, ActorWord::Hp) == 0 || ((word(e, ActorWord::State) ^ kTargetState) & kTargetMask)) return false;
    if (word(e, ActorWord::Flags14) & kTargetHidden) return false;
    out.dx = wrap16(word(e, ActorWord::X) + word(e, ActorWord::Field42) - word(from, ActorWord::X));
    if (abs16(out.dx) >= reach) return false;
    out.dy = wrap16(word(e, ActorWord::Y) + 0x10 + word(e, ActorWord::Field44) - word(from, ActorWord::Y));
    return abs16(out.dy) < reach;
}

// The nearest target around the player character ($8FD797): each hit moves the limit to its vertical distance.
std::uint16_t nearest_to_player(Dog& d, std::uint16_t reach) {
    const std::uint16_t player = d.r16(script::kPlayer);
    std::uint16_t best = 0;
    int guard = 0;
    for (std::uint16_t e = d.r16(actors::kChain); e != 0 && ++guard < 256;
         e = d.r16(e + static_cast<std::size_t>(ActorWord::Next))) {
        Engagement at;
        if (!reachable(d, e, player, reach, at)) continue;
        reach = abs16(at.dy);
        best = e;
    }
    return best;
}

// $8FD731: commanded target ($1451), its attacker (+$80), previous target (+$24), otherwise nearest around the player.
// 0 = keins; out: Abstand vom Hund.
std::uint16_t find_target(Dog& d, std::uint16_t reach, Engagement& out) {
    const std::uint16_t dog = d.figure.address();
    const auto word = [&](std::uint16_t figure, ActorWord f) { return d.r16(figure + static_cast<std::size_t>(f)); };
    const auto delta = [&](std::uint16_t e, std::uint16_t dx, std::uint16_t dy) {
        out.dx = wrap16(word(e, ActorWord::X) + dx - d.block.get(ActorWord::X));
        out.dy = wrap16(word(e, ActorWord::Y) + dy - d.block.get(ActorWord::Y));
        d.block.set(ActorWord::Target, e);
        return e;
    };
    if (const std::uint16_t forced = d.r16(kForcedTarget)) {
        const std::uint16_t state = word(forced, ActorWord::State);
        if (word(forced, ActorWord::Hp) == 0 || !(state & kTargetListed))
            d.w16(kForcedTarget, 0);
        else if (state & kTargetState)
            return delta(forced, word(forced, ActorWord::Field42), wrap16(0x10 + word(forced, ActorWord::Field44)));
    }
    if (const std::uint16_t attacker = d.block.get(ActorWord::Partner))
        if (reachable(d, attacker, dog, reach, out)) {
            d.block.set(ActorWord::Target, attacker);
            return attacker;
        }
    if (const std::uint16_t old = d.block.get(ActorWord::Target))
        if (reachable(d, old, dog, reach, out)) return old;
    const std::uint16_t best = nearest_to_player(d, reach);
    if (best == 0) {
        d.block.set(ActorWord::Target, 0);
        return 0;
    }
    return delta(best, 0, 0);
}

// $8FD07F-$8FD09E: with sight range $0B0D and a target, he fights like an enemy. false: no target.
bool fight(Dog& d, FieldActors& actors) {
    const std::uint16_t sight = d.r16(kSight);
    if (sight == 0) {
        d.block.set(ActorWord::Target, 0);
        return false;
    }
    Engagement e;
    if (find_target(d, actors.path_context().path.dog_sight[sight & 7], e) == 0) return false;
    // $8FD087: he dodges up to his charge limit. This tick's charge is already in the block ($4F65 = +$2E).
    e.charged = !cmp_negative(d.block.get(ActorWord::Charge), actors.partner_charge_limit(actors::kDog));
    engage_target(actors, d.figure.address(), d.block, d.control, e);
    return true;
}

// $8FD0E8: stehen, umdrehen, ein paar Schritte, jeweils nach Zufall.
void rest(Dog& d) {
    const std::uint16_t tick = d.r16(script::kTick);
    const std::uint16_t until = d.block.get(ActorWord::BehaviourUntil);
    const bool due = (wrap16(until - tick) & 0x8000) != 0;
    bool carry = false;
    switch (d.state()) {
        case kRest: {
            if (!due) return;
            d.state(kTurn);
            carry = until >= tick;
            const std::uint16_t i = d.random(carry) & 0x0E;
            d.block.set(ActorWord::Facing, d.actors.path_context().movement.four_way[i >> 1]);
            return d.actors.start_held(d.block, d.r16(kActWalk));
        }
        case kTurn: {
            if (!(d.r16(kOldFlags) & 1)) return;
            d.state(kStep);
            carry = true;  // CMP in $8FD0F0 ging gleich aus
            const std::uint16_t r = d.random(carry) & 0x3F;
            d.block.set(ActorWord::BehaviourUntil, wrap16(r + 0x0A + (carry ? 1 : 0) + tick));
            return d.actors.start_held(d.block, d.r16(kActStep));
        }
        case kStep:
            if (!due) return;
            carry = until >= tick;
            break;
        default:
            carry = d.state() >= kStep;  // CMP #$000C
            break;
    }
    d.state(kRest);
    const std::uint16_t r = d.random(carry) & 0xFF;
    d.block.set(ActorWord::BehaviourUntil, wrap16(r + 0x3C + (carry ? 1 : 0) + tick));
    d.actors.start_action(d.block, d.r16(kActRest));
}

// $8F9855 and $8FA75B: path to the sniff point. Negative: no block is available.
std::uint16_t path_to_point(Dog& d) {
    const std::uint16_t x = d.control.take_path(d.figure);
    if (x & 0x8000) return x;
    d.w16(kFlagsAt + x, wrap16(d.r16(kFlagsAt + x) | kPointPath));
    d.control.aim_point(x, d.r16(figure_ram::kSniffX), d.r16(figure_ram::kSniffY),
                        static_cast<std::uint8_t>(d.r16(figure_ram::kSniffLevel)));
    return x;
}

// $908260: gehen, ohne Schrittweite stehen.
void walk_on(Dog& d) {
    const bool still = (d.block.get(ActorWord::MaxStep) & 0xFF) == 0;
    d.actors.start_action(d.block, d.r16(still ? kActStand : kActWalk));
}

// $8FD0A1: kein Anlass zu folgen. Ist ein Punkt gesetzt, geht er dorthin.
void idle(Dog& d) {
    if (d.r16(figure_ram::kSniffSet) != 0) {
        const std::uint16_t x = path_to_point(d);
        if (!(x & 0x8000)) {
            if (d.r16(kFlagsAt + x) & kFound) {
                d.control.steer(d.figure, x);
                d.state(figure_ram::kDogToSniff);
                return walk_on(d);
            }
            return rest(d);
        }
    }
    d.control.release(d.figure);
    rest(d);
}

// $8FCFAD: L or R held. He sniffs: moves to the sniff point, stands still if there is no point or path. Unlike when
// While resting, he is already steered there without a completed path ($8F9BD5 before the check) and keeps his block
// occupied.
void sniff(Dog& d) {
    d.state(figure_ram::kDogToSniff);
    if (d.r16(figure_ram::kSniffSet) != 0) {
        const std::uint16_t x = path_to_point(d);
        if (!(x & 0x8000)) {
            d.control.follow_trail(d.figure, x);
            if (d.r16(kFlagsAt + x) & kFound) return walk_on(d);
        }
    }
    d.actors.start_action(d.block, d.r16(kActStand));
}

// $8FD236: without KP. He frees his path and lies down (entry $1449), unless the boy is far ahead.
void down(Dog& d) {
    d.control.release(d.figure);
    if (follow(d, kDownLimits)) return;
    d.state(kDown);
    d.actors.start_action(d.block, d.r16(kActDown));
}

}  // namespace

void ScriptSteering::partner(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) {
    if (control & 0x8000) return actors.note("Hund ohne Spur ($8FD045)");
    const PathContext path = actors.path_context();
    ControlBlocks c(actors.wram(), &path);
    FigureRef figure(actors.wram(), actor, &block);
    Dog d{actors, block, c, figure, control};
    c.use(control);  // $8FD048
    c.aim_at(FigureRef(actors.wram(), actors::kBoy), control);
    if (block.get(ActorWord::Hp) == 0) {
        down(d);
        if (!c.unsupported.empty()) actors.note(c.unsupported);
        return;
    }
    // L or R: in tight spaces he follows first and then sniffs ($8FD05C); otherwise he sniffs immediately ($8FD071).
    const bool shoulder = (actors.pad_held() & kPadShoulder) != 0;
    if (shoulder && d.r16(kNarrow) == 0) {
        sniff(d);
    } else if (!follow(d, kWideLimits)) {
        if (shoulder)
            sniff(d);
        else if (!fight(d, actors))
            idle(d);
    }
    if (!c.unsupported.empty()) actors.note(c.unsupported);
}

}  // namespace evermore

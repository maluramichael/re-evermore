// Der Hund als Begleiter ($8FD03D, Typ 6): Ziel seiner Spur (+$98) ist der Junge; je nach Länge der Spur läuft, geht
// oder rennt er ($8FD169); mit einem Ziel in Sicht kämpft er ($8FD07F), sonst ruht er: stehen, sich umsehen, ein
// paar Schritte ($8FD0A1). Ohne KP bleibt er liegen und kommt nur nach, wenn der Junge weit weg ist ($8FD236). Mit L
// oder R wittert er ($8FCFAD).
#include "scene/figure_ram.h"
#include "scene/steering.h"

#include "core/bytes.h"
#include "scene/actors.h"
#include "script/vm.h"

namespace evermore {
namespace {

using figure_ram::kOldFlags;
constexpr std::size_t kNarrow = 0x23C3;  // nicht 0: kurze Folgeabstände
constexpr std::size_t kLimits = 0x146C;  // vier Wörter: weit, gehen, losgehen, nah (in Zellen)
constexpr std::size_t kSight = 0x0B0D;   // Sichtstufe des Hundes für Ziele
constexpr std::size_t kForcedTarget = 0x1451;
// $1445-$144F: Aktionseinträge der Ausrüstung ($8F9441).
constexpr std::size_t kActStand = 0x1445, kActWalk = 0x1447, kActDown = 0x1449, kActRest = 0x144B, kActStep = 0x144D;
constexpr std::uint16_t kPadShoulder = 0x0030;
constexpr std::uint16_t kTargetState = 0x0100, kTargetMask = 0x4106, kTargetHidden = 0x0040;
constexpr std::uint16_t kTargetListed = 0x0300;                // aktiv oder wartend
constexpr std::uint16_t kFound = 0x0020, kPointPath = 0x1000;  // $3C12: Weg steht; Block aus $8F9855
constexpr std::size_t kFlagsAt = 0x3C12;
// +$78 des Hundes
constexpr std::uint16_t kRun = 1, kWalk = 2, kDown = 0x0A, kRest = 0x0B, kStep = 0x0C, kTurn = 0x0D;

// Folgeabstände in Zellen: weit, gehen, losgehen, nah ($8FD169, ohne KP $8FD236); in engen Räumen ($23C3) eigene.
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

// $8FD20A (rennen, gibt +$6A frei) bzw. $8FD222 (gehen): neu losgehen; die Lenkung nimmt dabei Block 0.
void set_off(Dog& d, std::uint16_t mode) {
    if (mode == kRun) d.control.release(d.figure);
    d.state(mode);
    d.block.set(ActorWord::Target, 0);
    d.control.steer(d.figure, 0);
    if (mode == kRun) return d.actors.run_script(d.block);
    d.actors.walk(d.block);
}

// $8FD1A0: true, wenn der Hund diesen Takt der Spur folgt; wide sind die Abstände außerhalb enger Räume.
bool follow(Dog& d, const Limits& wide) {
    const Limits limit = d.r16(kNarrow) != 0 ? kNarrowLimits : wide;
    d.w16(kLimits, limit.far);
    d.w16(kLimits + 2, limit.walking);
    d.w16(kLimits + 4, limit.start);
    d.w16(kLimits + 6, limit.near);
    const auto length = [&](std::uint16_t cells) {
        return d.control.trail_length(d.x, static_cast<std::uint8_t>(cells));
    };
    if (d.state() == kRun) {
        if (length(limit.near).within) return false;
        d.control.steer(d.figure, d.x);
        d.actors.run_script(d.block);
        return true;
    }
    const ControlBlocks::TrailLength t = length(limit.far);
    const bool walks = d.state() == kWalk;
    if (!t.within) {
        set_off(d, kRun);
        return true;
    }
    if (!walks) {
        if (t.cells < limit.start) return false;
        set_off(d, kWalk);
        return true;
    }
    if (t.cells >= limit.walking) {
        d.control.steer(d.figure, d.x);
    } else if (t.cells >= limit.near && !(d.r16(kOldFlags) & 1)) {
        d.control.follow_trail(d.figure, d.x);
    } else {
        return false;
    }
    d.actors.walk(d.block);
    return true;
}

// $8FD7D9: ist e angreifbar und waagerecht wie senkrecht näher als reach an der Figur from? Dann der Abstand.
bool reachable(Dog& d, std::uint16_t e, std::uint16_t from, std::uint16_t reach, Engagement& out) {
    const auto word = [&](std::uint16_t figure, ActorWord f) { return d.r16(figure + static_cast<std::size_t>(f)); };
    if (word(e, ActorWord::Hp) == 0 || ((word(e, ActorWord::State) ^ kTargetState) & kTargetMask)) return false;
    if (word(e, ActorWord::Flags14) & kTargetHidden) return false;
    out.dx = wrap16(word(e, ActorWord::X) + word(e, ActorWord::Field42) - word(from, ActorWord::X));
    if (abs16(out.dx) >= reach) return false;
    out.dy = wrap16(word(e, ActorWord::Y) + 0x10 + word(e, ActorWord::Field44) - word(from, ActorWord::Y));
    return abs16(out.dy) < reach;
}

// Das nächste Ziel um die Spielerfigur ($8FD797): jeder Treffer zieht die Grenze auf seinen senkrechten Abstand.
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

// $8FD731: das befohlene Ziel ($1451), sein Angreifer (+$80), das alte (+$24), sonst das nächste um die Spielerfigur.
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

// $8FD07F-$8FD09E: mit Sichtstufe $0B0D und Ziel kämpft er wie ein Gegner. false: er hat keins.
bool fight(Dog& d, FieldActors& actors) {
    const std::uint16_t sight = d.r16(kSight);
    if (sight == 0) {
        d.block.set(ActorWord::Target, 0);
        return false;
    }
    Engagement e;
    if (find_target(d, actors.path_context().path.dog_sight[sight & 7], e) == 0) return false;
    // $8FD087: bis zu seiner Ladegrenze weicht er aus. Die Ladung dieses Takts steht schon im Block ($4F65 = +$2E).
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

// $8F9855 und $8FA75B: ein Weg zum Witterpunkt. Negativ: kein Block frei.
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

// $8FCFAD: L oder R gehalten. Er wittert: zum Witterpunkt, ohne Punkt oder Weg bleibt er stehen. Anders als beim
// Ruhen lenkt er auch ohne fertigen Weg schon dorthin ($8F9BD5 vor der Prüfung) und lässt seinen Block belegt.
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

// $8FD236: ohne KP. Er gibt seinen Weg frei und liegt (Eintrag $1449), außer der Junge ist ihm weit voraus.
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
    // L oder R: in engen Räumen folgt er erst und wittert dann ($8FD05C), sonst wittert er gleich ($8FD071).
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

// Enemy logic per frame, on the enemy's turn. Rooted enemies (type 8, $8FD6A5) and the tar skull (type $0E,
// $8FD6BF) only attack. Flying enemies (type $0C, $8FD4A5) hover and then follow walking enemy logic (type 0,
// $8FD2F5). State +$78: 3 evade while recharging, 4 stand, 5 roam, 6 return home, 7 attack, 8 approach the
// target. Decide again at animation command $21 or when there is no state. Otherwise follow the path or wait
// until bumped. Paths and pathfinding use the same control blocks as the dog (scene/steering). Derivation:
// secret-of-evermore-re docs/combat.md, "Gegner-KI".
#include "scene/figure_ram.h"
#include "scene/steering.h"

#include "core/bytes.h"
#include "scene/actors.h"
#include "script/vm.h"

namespace evermore {
namespace {

using figure_ram::kOldFlags, figure_ram::kOldState;
constexpr std::uint8_t kOpDecide = 0x21;  // Animation command that triggers a new decision
// +$78
constexpr std::uint16_t kEvade = 3, kStand = 4, kWander = 5, kHome = 6, kAttack = 7, kApproach = 8;
constexpr std::uint16_t kBumped = 0x0001, kBumpedAside = 0x0005;       // $0EBA (+$12): Bumped, following a path
constexpr std::uint16_t kStateCommanded = 0x0002;                      // $0EB8: Alternate behavior ($8FD718)
constexpr std::uint16_t kStateSteered = 0x0800;                        // $0EB8: Path came from $8F9BC6
constexpr std::uint16_t kStateNoPath = 0x0400;                         // +$10: Without a control block
constexpr std::uint16_t kTargetGone = 0x0020, kTargetHidden = 0x0100;  // Target: +$10, +$14
constexpr std::uint16_t kPartyToggle = actors::kBoy ^ actors::kDog;    // $8FD84C
constexpr std::uint16_t kPartnerBias = 20;                             // How much closer the partner must be ($8FD874)
constexpr std::uint16_t kStuckTicks = 0x14;    // +$0E: Number of ticks before counting as bumped ($8FD95D)
constexpr std::uint16_t kHeightReach = 0x140;  // Height difference allowed for a shot ($8FD9B1)
constexpr std::uint16_t kChargeFull = 0x0400;
constexpr std::size_t kAnimTicks = 0x0E;
constexpr int kRecRadius = 0x0D, kRecRange = 0x13, kRecWalk = 0x34;  // Character block (+$60)
constexpr int kRecChance = 0x15;                // Types 8 and $0E: Attack if the random value (8 bits) is below this.
constexpr std::uint16_t kFlutterBits = 0x0E96;  // Shift register shared by all flying enemies ($8FD4B5)
constexpr std::uint16_t kFlightLow = 0x50, kFlightHigh = 0x280, kFlightStep = 0x10;

struct Monster {
    FieldActors& actors;
    std::uint16_t self;
    ActorBlock& block;
    ControlBlocks& control;
    FigureRef& figure;
    const PathContext& path;
    std::uint16_t dx = 0, dy = 0;  // DP $02/$04: Distance to target

    std::uint16_t r16(std::size_t at) const { return read_u16(actors.wram(), at); }
    void w16(std::size_t at, std::uint16_t v) { write_u16(actors.wram(), at, v); }
    std::uint16_t get(ActorWord w) const { return block.get(w); }
    void set(ActorWord w, std::uint16_t v) { block.set(w, v); }
    std::uint16_t of(std::uint16_t e, ActorWord w) const { return r16(e + static_cast<std::size_t>(w)); }
    std::uint16_t state() const { return get(ActorWord::Behaviour); }
    void state(std::uint16_t v) { set(ActorWord::Behaviour, v); }
    std::uint16_t random(bool& carry) { return script::random_step(actors.wram(), carry); }
    std::uint16_t distance(std::uint16_t x, std::uint16_t y) const {  // |Δx| + |Δy| from its own position
        return wrap16(abs16(wrap16(x - get(ActorWord::X))) + abs16(wrap16(y - get(ActorWord::Y))));
    }
};

// $8FD823: Target the controlled boy or his partner if alive and more than 20 closer. Held and hidden
// figures are excluded. Sets +$24 and the distance. Returns false without a target.
bool pick_target(Monster& m) {
    std::uint16_t target = m.r16(script::kPlayer);
    const std::uint16_t partner = target ^ kPartyToggle;
    if (m.of(partner, ActorWord::Hp) != 0) {
        const std::uint16_t mine = m.distance(m.of(target, ActorWord::X), m.of(target, ActorWord::Y));
        const std::uint16_t other = m.distance(m.of(partner, ActorWord::X), m.of(partner, ActorWord::Y));
        if (cmp_negative(wrap16(other + kPartnerBias), mine)) target = partner;
    }
    m.dx = wrap16(m.of(target, ActorWord::X) - m.get(ActorWord::X));
    m.dy = wrap16(m.of(target, ActorWord::Y) - m.get(ActorWord::Y));
    const bool away =
        (m.of(target, ActorWord::State) & kTargetGone) || (m.of(target, ActorWord::Flags14) & kTargetHidden);
    m.set(ActorWord::Target, away ? 0 : target);
    return !away;
}

// $8FD8F5: Stand until a randomly chosen frame tick.
void stand_a_while(Monster& m, bool carry) {
    m.state(kStand);
    const std::uint16_t r = m.random(carry) & 0x7F;
    m.set(ActorWord::BehaviourUntil, wrap16(r + 0x14 + (carry ? 1 : 0) + m.r16(script::kTick)));
    m.actors.stand(m.block);
}

// $8FD90F: Walk in a random direction. Duration comes from the middle byte of the random state ($0134).
void wander_a_while(Monster& m, bool carry) {
    m.state(kWander);
    m.set(ActorWord::Facing, m.random(carry) & 0x0C);
    const std::uint16_t r = m.r16(script::kRng + 1) & 0x3F;
    m.set(ActorWord::BehaviourUntil, wrap16(r + 0x1E + (carry ? 1 : 0) + m.r16(script::kTick)));
    m.actors.walk(m.block);
}

// $8FD8C1: With no target, alternate standing and roaming. The last comparison supplies carry for the random draw.
void idle(Monster& m) {
    m.control.release(m.figure);
    const std::uint16_t now = m.state();
    if (now != kStand && now != kWander) {
        m.set(ActorWord::BehaviourUntil, 0);
        return wander_a_while(m, now >= kWander);
    }
    const std::uint16_t until = m.get(ActorWord::BehaviourUntil), tick = m.r16(script::kTick);
    if (!cmp_negative(until, tick)) return;
    if (now == kStand) return wander_a_while(m, until >= tick);
    stand_a_while(m, until >= tick);
}

// $8FDB76: While recharging, move away from the target with directional spread until bumped.
void evade(Monster& m) {
    if (m.state() == kEvade && !(m.r16(kOldFlags) & kBumped))
        return m.actors.start_held(m.block, m.actors.record(m.get(ActorWord::Stats), kRecWalk));
    m.control.release(m.figure);
    m.state(kEvade);
    const std::uint16_t target = m.get(ActorWord::Target);
    bool carry = m.control.face_point(m.figure, m.of(target, ActorWord::X), m.of(target, ActorWord::Y));
    const std::uint16_t i = m.random(carry) & 0x3E;
    const std::uint16_t turn = m.path.path.dodge[i / 2u];
    // Both terms are even. The mask discards the carry from the draw.
    m.set(ActorWord::Facing, wrap16(((turn + m.get(ActorWord::Facing)) ^ 0x08) & 0x0E));
    m.actors.walk(m.block);
}

// $8FD97B: Is the target in range and aligned horizontally or vertically?
bool in_line(const Monster& m) {
    if (((m.r16(kOldFlags) ^ kBumpedAside) & kBumpedAside) == 0) return true;
    const std::uint16_t target = m.get(ActorWord::Target);
    const std::uint16_t mine = m.get(ActorWord::Level);
    if (!(mine & kAttrLevelFree)) {
        const std::uint16_t differ = mine ^ m.of(target, ActorWord::Level);
        if ((differ & kAttrLevel) && !(differ & kAttrLevelFree)) return false;
    }
    // Target height: +$1E plus +$20 * 16, with carry from shifts and addition.
    const std::uint16_t rise = m.of(target, ActorWord::Height2);
    const unsigned sum = wrap16(rise << 4) + m.of(target, ActorWord::Height) + ((rise >> 12) & 1u);
    const std::uint16_t gap = wrap16(wrap16(sum) - m.get(ActorWord::Height) - (sum > 0xFFFF ? 0 : 1));
    if (abs16(gap) >= kHeightReach) return false;
    const std::uint16_t radius = m.actors.record(m.of(target, ActorWord::Stats), kRecRadius);
    const std::uint16_t narrow = wrap16((radius >> 1) + 5 + (radius & 1));
    const std::uint16_t range = m.actors.record(m.get(ActorWord::Stats), kRecRange);
    if (abs16(m.dx) >= range) return false;
    if (abs16(m.dx) < narrow) return abs16(m.dy) < range;
    return abs16(m.dy) < narrow;
}

// $8FDBC7: the attack on the target, in the direction it faces.
void strike(Monster& m) {
    const std::uint16_t target = m.get(ActorWord::Target);
    if (m.of(target, ActorWord::Partner) == 0) m.w16(target + static_cast<std::size_t>(ActorWord::Partner), m.self);
    m.state(kAttack);
    m.actors.attack(m.self, m.block);
}

// $8FD9F5: Face the target and attack.
void attack(Monster& m) {
    m.control.release(m.figure);
    m.set(ActorWord::Facing, quadrant(m.dx, m.dy));
    strike(m);
}

// $8FDA17: Approach the target along the path. Without a control block, steer by feel ($8FAB43).
void approach(Monster& m) {
    m.state(kApproach);
    const std::uint16_t target = m.get(ActorWord::Target);
    const std::uint16_t x =
        (m.get(ActorWord::State) & kStateNoPath) ? std::uint16_t{0xFFFF} : m.control.take_path(m.figure);
    if (!negative16(x)) {
        m.control.aim_at(FigureRef(m.actors.wram(), target), x);
        m.control.follow_trail(m.figure, x);
    } else {
        m.control.head_open(m.figure, m.of(target, ActorWord::X), m.of(target, ActorWord::Y));
    }
    m.actors.walk(m.block);
}

// $8FD965: With a target, recharge, attack or move closer.
void engage(Monster& m, bool charged) {
    if (!charged) return evade(m);
    if (in_line(m)) return attack(m);
    approach(m);
}

void engage(Monster& m) {
    engage(m, m.get(ActorWord::Charge) >= kChargeFull);
}

// $8FDA51: If too far from home, return until within half the leash distance. true means returning home.
bool leashed(Monster& m) {
    std::uint16_t limit = m.get(ActorWord::Leash);
    if (limit == 0) return false;
    if (m.state() == kHome) limit >>= 1;
    const std::uint16_t home_x = m.get(ActorWord::HomeX), home_y = m.get(ActorWord::HomeY);
    if (cmp_negative(m.distance(home_x, home_y), limit)) return false;
    std::uint16_t x = 0;
    if (m.get(ActorWord::State) & kStateNoPath) {
        // $8FDA8A skips setting the target. $8F9BC6 (LDX $4E) then steers using the unchecked block in DP $4E.
        // That can be another figure's block or $FFFF ($8F9852, no free block, so follow_trail reads bank $7F).
        // The value in the original also depends on the CPU time spent in the idle loop. The engine uses its last
        // block.
        x = m.r16(figure_ram::kDpControl);
    } else {
        x = m.control.take_path(m.figure);
        if (negative16(x)) return false;
        const auto level = static_cast<std::uint8_t>(cell_level(m.path.grid.attribute_at(home_x, home_y)));
        m.control.aim_point(x, home_x, home_y, level);
    }
    m.state(kHome);
    m.control.steer(m.figure, x);
    m.actors.walk(m.block);
    return true;
}

// $8FD932: Between decisions, follow the path if there is one, otherwise wait until bumped. true triggers a
// new decision.
bool carry_on(Monster& m) {
    if (const std::uint16_t x = m.get(ActorWord::Attached1); !negative16(x)) {
        if (m.r16(kOldState) & kStateSteered)
            m.control.steer(m.figure, x);
        else
            m.control.follow_trail(m.figure, x);
        m.actors.walk(m.block);
        return false;
    }
    return (m.r16(kOldFlags) & kBumped) && m.block.word(kAnimTicks) >= kStuckTicks;
}

// $8FD718: On command (type $0A or $0EB8 bit 1), follow target +$24 at the decision command. With no target,
// go home or roam. Otherwise follow the path and stand if bumped.
void commanded(Monster& m, std::uint8_t opcode) {
    if (opcode != kOpDecide) {
        if (carry_on(m)) stand_a_while(m, true);
        return;
    }
    if (m.get(ActorWord::Target) != 0) return approach(m);
    if (!leashed(m)) idle(m);
}

void think(Monster& m, std::uint8_t opcode) {
    if (m.r16(kOldState) & kStateCommanded) return commanded(m, opcode);
    if (opcode != kOpDecide && m.state() != 0) {
        // Check the target and shot every frame while approaching the target.
        if (m.state() == kApproach) {
            if (!pick_target(m)) return idle(m);
            return engage(m);
        }
        if (!carry_on(m)) return;
    }
    if (leashed(m)) return;
    if (!pick_target(m)) return idle(m);
    engage(m);
}

// $8FD645, $8FD6BF: an enemy that never leaves its place attacks when it is charged and a random byte lies below +$15
// of its record.
bool strikes_now(Monster& m) {
    if (cmp_negative(m.get(ActorWord::Charge), kChargeFull)) return false;
    bool carry = true;  // CMP #$0400 found equal or greater.
    const std::uint16_t roll = m.random(carry) & 0xFF;
    return cmp_negative(roll, m.actors.record(m.get(ActorWord::Stats), kRecChance));
}

// Sets the distance to the target; true when it is below +$13 of the record on both axes.
bool in_reach(Monster& m, std::uint16_t target) {
    const std::uint16_t range = m.actors.record(m.get(ActorWord::Stats), kRecRange);
    m.dx = wrap16(m.of(target, ActorWord::X) - m.get(ActorWord::X));
    m.dy = wrap16(m.of(target, ActorWord::Y) - m.get(ActorWord::Y));
    return abs16(m.dx) < range && abs16(m.dy) < range;
}

// $8FD6A5 with $8FD645: Rooted. Attack the boy ($0F40) if in range, otherwise the dog ($0F42) if in range.
// Stand if neither is in reach.
void rooted(Monster& m) {
    if (!strikes_now(m)) return m.actors.stand(m.block);
    for (const std::uint16_t holder : {script::kBoy, script::kDog}) {
        const std::uint16_t target = m.r16(holder);
        if (target == 0 || m.of(target, ActorWord::Hp) == 0) continue;
        if (!in_reach(m, target)) continue;
        m.set(ActorWord::Target, target);
        return attack(m);
    }
    m.actors.stand(m.block);
}

// $8FD6BF: the tar skull. It only looks at the controlled figure, turns to one of eight directions and strikes, also at
// one without HP. Its neck and the hits are in its animation (sprite/segments.h).
void tar_skull(Monster& m) {
    const std::uint16_t target = m.r16(script::kPlayer);
    // $90824B is the walking action; for a figure that may not step it is the standing one.
    if (!strikes_now(m) || !in_reach(m, target)) return m.actors.walk(m.block);
    m.set(ActorWord::Facing, compass(m.dx, m.dy));
    m.set(ActorWord::Target, target);
    strike(m);
}

// $8FD4A5: Before enemy logic, move 16 units up or down within the bounds, using the next bit of $0E96.
void flutter(Monster& m) {
    const std::uint16_t height = m.get(ActorWord::Height);
    bool down = height >= kFlightHigh;
    if (height >= kFlightLow && height < kFlightHigh) {
        std::uint16_t bits = m.r16(kFlutterBits);
        down = (bits & 1) != 0;  // LSR
        bits >>= 1;
        if (bits == 0) {
            bool carry = down;
            const std::uint16_t r = m.random(carry);
            down = (r & 1) != 0;  // SEC, ROR: The next bit is consumed immediately.
            bits = wrap16((r >> 1) | 0x8000);
        }
        m.w16(kFlutterBits, bits);
    }
    m.set(ActorWord::Height, wrap16(down ? height - kFlightStep : height + kFlightStep));
}

}  // namespace

void engage_target(FieldActors& actors, std::uint16_t actor, ActorBlock& block, ControlBlocks& control,
                   const Engagement& e) {
    const PathContext path = actors.path_context();
    FigureRef figure(actors.wram(), actor, &block);
    Monster m{actors, actor, block, control, figure, path, e.dx, e.dy};
    engage(m, e.charged);
}

void ScriptSteering::enemy(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint8_t type,
                           std::uint8_t opcode) {
    const PathContext path = actors.path_context();
    ControlBlocks c(actors.wram(), &path);
    FigureRef figure(actors.wram(), actor, &block);
    Monster m{actors, actor, block, c, figure, path};
    if (type == kEnemyRooted) {
        rooted(m);
    } else if (type == kEnemyTarSkull) {
        tar_skull(m);
    } else if (type == kEnemyCommanded) {
        commanded(m, opcode);
    } else {
        if (type == kEnemyFlyer) flutter(m);
        think(m, opcode);
    }
    if (!c.unsupported.empty()) actors.note(c.unsupported);
}

}  // namespace evermore

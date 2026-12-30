// Die Gegnerlogik, je Bild im Zug des Gegners: festgewachsene (Typ 8, $8FD6A5) und der Teerschädel (Typ $0E, $8FD6BF)
// greifen nur an, fliegende (Typ $0C, $8FD4A5) schweben und folgen dann der Logik der laufenden (Typ 0, $8FD2F5).
// Zustand +$78: 3 beim Nachladen ausweichen, 4 stehen, 5 umherlaufen, 6 zurück zur Heimat, 7 Angriff, 8 auf das Ziel
// zu. Neu entschieden wird am Befehl $21 seiner Animation oder ohne Zustand; sonst folgt er seinem Weg oder wartet, bis
// er angestoßen ist. Wege und Wegsuche sind dieselben Steuerblöcke wie beim Hund (scene/steering). Herleitung:
// secret-of-evermore-re docs/combat.md, "Gegner-KI".
#include "scene/figure_ram.h"
#include "scene/steering.h"

#include "core/bytes.h"
#include "scene/actors.h"
#include "script/vm.h"

namespace evermore {
namespace {

using figure_ram::kOldFlags, figure_ram::kOldState;
constexpr std::uint8_t kOpDecide = 0x21;  // Befehl der Animation, an dem neu entschieden wird
// +$78
constexpr std::uint16_t kEvade = 3, kStand = 4, kWander = 5, kHome = 6, kAttack = 7, kApproach = 8;
constexpr std::uint16_t kBumped = 0x0001, kBumpedAside = 0x0005;       // $0EBA (+$12): angestoßen, auf einem Weg
constexpr std::uint16_t kStateCommanded = 0x0002;                      // $0EB8: anderer Ablauf ($8FD718)
constexpr std::uint16_t kStateSteered = 0x0800;                        // $0EB8: der Weg kam von $8F9BC6
constexpr std::uint16_t kStateNoPath = 0x0400;                         // +$10: ohne Steuerblock
constexpr std::uint16_t kTargetGone = 0x0020, kTargetHidden = 0x0100;  // Ziel: +$10, +$14
constexpr std::uint16_t kPartyToggle = actors::kBoy ^ actors::kDog;    // $8FD84C
constexpr std::uint16_t kPartnerBias = 20;                             // so viel näher muss der Partner sein ($8FD874)
constexpr std::uint16_t kStuckTicks = 0x14;    // +$0E: ab so vielen Takten gilt Anstoßen ($8FD95D)
constexpr std::uint16_t kHeightReach = 0x140;  // Höhenabstand für einen Schuss ($8FD9B1)
constexpr std::uint16_t kChargeFull = 0x0400;
constexpr std::size_t kAnimTicks = 0x0E;
constexpr int kRecRadius = 0x0D, kRecRange = 0x13, kRecWalk = 0x34;  // Charakterblock (+$60)
constexpr int kRecChance = 0x15;                // types 8 and $0E: Angriff, wenn der Zufall (8 Bit) darunter liegt
constexpr std::uint16_t kFlutterBits = 0x0E96;  // Schieberegister aller Fluggegner ($8FD4B5)
constexpr std::uint16_t kFlightLow = 0x50, kFlightHigh = 0x280, kFlightStep = 0x10;

struct Monster {
    FieldActors& actors;
    std::uint16_t self;
    ActorBlock& block;
    ControlBlocks& control;
    FigureRef& figure;
    const PathContext& path;
    std::uint16_t dx = 0, dy = 0;  // DP $02/$04: Abstand zum Ziel

    std::uint16_t r16(std::size_t at) const { return read_u16(actors.wram(), at); }
    void w16(std::size_t at, std::uint16_t v) { write_u16(actors.wram(), at, v); }
    std::uint16_t get(ActorWord w) const { return block.get(w); }
    void set(ActorWord w, std::uint16_t v) { block.set(w, v); }
    std::uint16_t of(std::uint16_t e, ActorWord w) const { return r16(e + static_cast<std::size_t>(w)); }
    std::uint16_t state() const { return get(ActorWord::Behaviour); }
    void state(std::uint16_t v) { set(ActorWord::Behaviour, v); }
    std::uint16_t random(bool& carry) { return script::random_step(actors.wram(), carry); }
    std::uint16_t distance(std::uint16_t x, std::uint16_t y) const {  // |Δx| + |Δy| zur eigenen Lage
        return wrap16(abs16(wrap16(x - get(ActorWord::X))) + abs16(wrap16(y - get(ActorWord::Y))));
    }
};

// $8FD823: der gesteuerte Junge, oder sein Partner, wenn der lebt und um mehr als 20 näher ist. Gehaltene und
// versteckte zählen nicht. Setzt +$24 und den Abstand; false ohne Ziel.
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

// $8FD8F5: stehen bis zu einem gewürfelten Bildtakt.
void stand_a_while(Monster& m, bool carry) {
    m.state(kStand);
    const std::uint16_t r = m.random(carry) & 0x7F;
    m.set(ActorWord::BehaviourUntil, wrap16(r + 0x14 + (carry ? 1 : 0) + m.r16(script::kTick)));
    m.actors.stand(m.block);
}

// $8FD90F: in eine gewürfelte Richtung laufen; die Dauer kommt aus dem mittleren Byte des Zufalls ($0134).
void wander_a_while(Monster& m, bool carry) {
    m.state(kWander);
    m.set(ActorWord::Facing, m.random(carry) & 0x0C);
    const std::uint16_t r = m.r16(script::kRng + 1) & 0x3F;
    m.set(ActorWord::BehaviourUntil, wrap16(r + 0x1E + (carry ? 1 : 0) + m.r16(script::kTick)));
    m.actors.walk(m.block);
}

// $8FD8C1: ohne Ziel wechseln Stehen und Umherlaufen. Der Übertrag in den Zufall kommt aus dem letzten Vergleich.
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

// $8FDB76: beim Nachladen vom Ziel weg in eine gestreute Richtung, bis er anstößt.
void evade(Monster& m) {
    if (m.state() == kEvade && !(m.r16(kOldFlags) & kBumped))
        return m.actors.start_held(m.block, m.actors.record(m.get(ActorWord::Stats), kRecWalk));
    m.control.release(m.figure);
    m.state(kEvade);
    const std::uint16_t target = m.get(ActorWord::Target);
    bool carry = m.control.face_point(m.figure, m.of(target, ActorWord::X), m.of(target, ActorWord::Y));
    const std::uint16_t i = m.random(carry) & 0x3E;
    const std::uint16_t turn = m.path.path.dodge[i / 2u];
    // Beide Summanden sind gerade, der Übertrag des Zugs fällt mit der Maske weg.
    m.set(ActorWord::Facing, wrap16(((turn + m.get(ActorWord::Facing)) ^ 0x08) & 0x0E));
    m.actors.walk(m.block);
}

// $8FD97B: steht das Ziel in Schussweite auf einer Linie (waagerecht oder senkrecht)?
bool in_line(const Monster& m) {
    if (((m.r16(kOldFlags) ^ kBumpedAside) & kBumpedAside) == 0) return true;
    const std::uint16_t target = m.get(ActorWord::Target);
    const std::uint16_t mine = m.get(ActorWord::Level);
    if (!(mine & kAttrLevelFree)) {
        const std::uint16_t differ = mine ^ m.of(target, ActorWord::Level);
        if ((differ & kAttrLevel) && !(differ & kAttrLevelFree)) return false;
    }
    // Höhe des Ziels: +$1E plus +$20 * 16, mit den Überträgen der Schieberei und der Addition.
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

// $8FD9F5: Blick zum Ziel und Angriff.
void attack(Monster& m) {
    m.control.release(m.figure);
    m.set(ActorWord::Facing, quadrant(m.dx, m.dy));
    strike(m);
}

// $8FDA17: auf das Ziel zu, über seinen Weg; ohne Steuerblock nach Gefühl ($8FAB43).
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

// $8FD965: mit Ziel: nachladen, angreifen oder näher heran.
void engage(Monster& m, bool charged) {
    if (!charged) return evade(m);
    if (in_line(m)) return attack(m);
    approach(m);
}

void engage(Monster& m) {
    engage(m, m.get(ActorWord::Charge) >= kChargeFull);
}

// $8FDA51: zu weit von der Heimat? Dann zurück (der Rückweg endet erst bei der halben Leine). true: geht heim.
bool leashed(Monster& m) {
    std::uint16_t limit = m.get(ActorWord::Leash);
    if (limit == 0) return false;
    if (m.state() == kHome) limit >>= 1;
    const std::uint16_t home_x = m.get(ActorWord::HomeX), home_y = m.get(ActorWord::HomeY);
    if (cmp_negative(m.distance(home_x, home_y), limit)) return false;
    std::uint16_t x = 0;
    if (m.get(ActorWord::State) & kStateNoPath) {
        // $8FDA8A springt am Setzen des Ziels vorbei: $8F9BC6 (LDX $4E) lenkt dann nach dem Block in DP $4E, ungeprüft,
        // auch nach dem einer anderen Figur oder nach $FFFF ($8F9852, kein Block frei; follow_trail liest dann Bank
        // $7F). Welcher dort steht, hängt im Original auch an der Leerlaufschleife (Rechenzeit); die Engine nimmt ihren
        // letzten.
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

// $8FD932: zwischen zwei Entscheidungen. Mit Weg folgt er ihm; ohne wartet er, bis er angestoßen ist. true: neu
// entscheiden.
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

// $8FD718: auf Befehl (Typ $0A, oder $0EB8 Bit 1): am Entscheidungsbefehl dem Ziel +$24 nach, ohne Ziel heim oder
// umherlaufen; sonst dem Weg folgen und, wenn er angestoßen ist, stehen.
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
        // Auf dem Weg zum Ziel prüft er in jedem Bild Ziel und Schuss.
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
    bool carry = true;  // CMP #$0400 ging gleich oder größer aus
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

// $8FD6A5 mit $8FD645: festgewachsen. Greift den Jungen ($0F40), sonst den Hund ($0F42) an, der in Reichweite steht;
// sonst steht er.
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

// $8FD4A5: vor der Gegnerlogik 16 Einheiten auf oder ab, zwischen den Grenzen nach dem nächsten Bit von $0E96.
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
            down = (r & 1) != 0;  // SEC, ROR: das nächste Bit ist gleich verbraucht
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

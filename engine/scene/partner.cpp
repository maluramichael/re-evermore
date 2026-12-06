// Der Hund als Begleiter ($8FD03D, Typ 6): Ziel seiner Spur (+$98) ist der Junge; je nach Länge der Spur läuft, geht
// oder rennt er ($8FD169), sonst ruht er: stehen, sich umsehen, ein paar Schritte ($8FD0A1). Nicht nachgebaut sind
// seine Kampfzweige (KP 0, Ziel in Reichweite, L oder R gehalten); sie melden sich.
#include "scene/steering.h"

#include <cstdlib>

#include "core/bytes.h"
#include "script/vm.h"

namespace evermore {
namespace {

constexpr std::uint16_t kBoy = 0x4E89;
constexpr std::size_t kChainHead = 0x3DDF, kControlled = 0x0F44, kTick = 0x0B19, kOldFlags = 0x0EBA;
constexpr std::size_t kNarrow = 0x23C3;  // nicht 0: kurze Folgeabstände
constexpr std::size_t kLimits = 0x146C;  // vier Wörter: weit, gehen, losgehen, nah (in Zellen)
constexpr std::size_t kSight = 0x0B0D;   // Sichtstufe des Hundes für Ziele
constexpr std::size_t kForcedTarget = 0x1451;
// $1445-$144F: Aktionseinträge der Ausrüstung ($8F9441); $1455-$145B: ein Punkt, an den der Hund will.
constexpr std::size_t kActStand = 0x1445, kActWalk = 0x1447, kActRest = 0x144B, kActStep = 0x144D;
constexpr std::size_t kPointX = 0x1455, kPointY = 0x1457, kPointLevel = 0x1459, kPointSet = 0x145B;
constexpr std::uint16_t kPadShoulder = 0x0030;
constexpr std::uint16_t kStateFree = 0x0040;  // +$10: $90811B hält die Steuerung an
constexpr std::uint16_t kTargetState = 0x0100, kTargetMask = 0x4106, kTargetHidden = 0x0040;
constexpr std::uint16_t kFound = 0x0020, kPointPath = 0x1000;  // $3C12: Weg steht; Block aus $8F9855
constexpr std::size_t kFlagsAt = 0x3C12;
// +$78 des Hundes
constexpr std::uint16_t kRun = 1, kWalk = 2, kToPoint = 9, kRest = 0x0B, kStep = 0x0C, kTurn = 0x0D;

struct Dog {
    FieldActors& actors;
    ActorBlock& block;
    ControlBlocks& control;
    FigureRef& figure;
    std::uint16_t x;  // Spur +$98

    std::uint16_t r16(std::size_t at) const { return read_u16(actors.wram(), at); }
    void w16(std::size_t at, std::uint16_t v) { write_u16(actors.wram(), at, v); }
    std::uint16_t state() const { return block.get(ActorWord::Field78); }
    void state(std::uint16_t v) { block.set(ActorWord::Field78, v); }
    std::uint16_t random(bool& carry) { return script::random_step(actors.wram(), carry); }
    void start_held(std::uint16_t entry) {  // $90811B
        block.set(ActorWord::State, wrap16(block.get(ActorWord::State) | kStateFree));
        actors.start_action(block, entry);
    }
};

// $8FD20A (rennen, gibt +$6A frei) bzw. $8FD222 (gehen): neu losgehen; die Lenkung nimmt dabei Block 0.
void set_off(Dog& d, std::uint16_t mode) {
    if (mode == kRun) d.control.release(d.figure);
    d.state(mode);
    d.block.set(ActorWord::SpawnArg, 0);
    d.control.steer(d.figure, 0);
    if (mode == kRun) return d.actors.run_script(d.block);
    d.actors.walk(d.block);
}

// $8FD169: true, wenn der Hund diesen Takt der Spur folgt.
bool follow(Dog& d) {
    const bool narrow = d.r16(kNarrow) != 0;
    const std::uint16_t far = narrow ? 4 : 10, walking = narrow ? 3 : 6, start = narrow ? 3 : 8, near = narrow ? 1 : 3;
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

// $8FD731: steht eine angreifbare Figur in Sichtweite um die Spielerfigur?
bool target_in_sight(Dog& d, std::uint16_t range) {
    const std::uint16_t player = d.r16(kControlled);
    const int px = d.r16(player + static_cast<std::size_t>(ActorWord::X));
    const int py = d.r16(player + static_cast<std::size_t>(ActorWord::Y));
    int guard = 0;
    for (std::uint16_t e = d.r16(kChainHead); e != 0 && ++guard < 256;
         e = d.r16(e + static_cast<std::size_t>(ActorWord::Next))) {
        const auto word = [&](ActorWord f) { return d.r16(e + static_cast<std::size_t>(f)); };
        if (word(ActorWord::Hp) == 0 || ((word(ActorWord::State) ^ kTargetState) & kTargetMask)) continue;
        if (word(ActorWord::Flags14) & kTargetHidden) continue;
        const int dx = static_cast<std::int16_t>(wrap16(word(ActorWord::X) + word(ActorWord::Field42) - px));
        const int dy = static_cast<std::int16_t>(wrap16(word(ActorWord::Y) + 0x10 + word(ActorWord::Field44) - py));
        if (std::abs(dx) < range && std::abs(dy) < range) return true;
    }
    return false;
}

// $8FD0E8: stehen, umdrehen, ein paar Schritte, jeweils nach Zufall.
void rest(Dog& d) {
    const std::uint16_t tick = d.r16(kTick);
    const std::uint16_t until = d.block.get(ActorWord::Field7A);
    const bool due = (wrap16(until - tick) & 0x8000) != 0;
    bool carry = false;
    switch (d.state()) {
        case kRest: {
            if (!due) return;
            d.state(kTurn);
            carry = until >= tick;
            const std::uint16_t i = d.random(carry) & 0x0E;
            d.block.set(ActorWord::Facing, d.actors.path_context().movement.four_way[i >> 1]);
            return d.start_held(d.r16(kActWalk));
        }
        case kTurn: {
            if (!(d.r16(kOldFlags) & 1)) return;
            d.state(kStep);
            carry = true;  // CMP in $8FD0F0 ging gleich aus
            const std::uint16_t r = d.random(carry) & 0x3F;
            d.block.set(ActorWord::Field7A, wrap16(r + 0x0A + (carry ? 1 : 0) + tick));
            return d.start_held(d.r16(kActStep));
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
    d.block.set(ActorWord::Field7A, wrap16(r + 0x3C + (carry ? 1 : 0) + tick));
    d.actors.start_action(d.block, d.r16(kActRest));
}

// $8FD0A1: kein Anlass zu folgen. Ist ein Punkt gesetzt, geht er dorthin.
void idle(Dog& d) {
    if (d.r16(kPointSet) != 0) {
        const std::uint16_t x = d.control.take_path(d.figure);
        if (!(x & 0x8000)) {  // $8F9855
            d.w16(kFlagsAt + x, wrap16(d.r16(kFlagsAt + x) | kPointPath));
            d.control.aim_point(x, d.r16(kPointX), d.r16(kPointY), static_cast<std::uint8_t>(d.r16(kPointLevel)));
            if (d.r16(kFlagsAt + x) & kFound) {
                d.control.steer(d.figure, x);
                d.state(kToPoint);
                const bool still = (d.block.get(ActorWord::MaxStep) & 0xFF) == 0;
                return d.actors.start_action(d.block, d.r16(still ? kActStand : kActWalk));
            }
            return rest(d);
        }
    }
    d.control.release(d.figure);
    rest(d);
}

}  // namespace

void ScriptSteering::partner(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) {
    if (control & 0x8000) return actors.note("Hund ohne Spur ($8FD045)");
    const PathContext path = actors.path_context();
    ControlBlocks c(actors.wram(), &path);
    FigureRef figure(actors.wram(), actor, &block);
    Dog d{actors, block, c, figure, control};
    c.aim_at(FigureRef(actors.wram(), kBoy), control);
    if (block.get(ActorWord::Hp) == 0) return actors.note("Hund ohne KP ($8FD236)");
    const bool shoulder = (actors.pad_held() & kPadShoulder) != 0;
    if (shoulder && d.r16(kNarrow) == 0) return actors.note("Hund mit L oder R ($8FCFAD)");
    if (!follow(d)) {
        if (shoulder) return actors.note("Hund mit L oder R ($8FCFAD)");
        const std::uint16_t sight = d.r16(kSight);
        if (d.r16(kForcedTarget) != 0 || block.get(ActorWord::Partner) != 0)
            actors.note("Hund mit Ziel ($8FD745)");
        else if (sight != 0 && target_in_sight(d, path.path.dog_sight[sight & 7]))
            actors.note("Hund greift an ($8FD085)");
        else {
            block.set(ActorWord::SpawnArg, 0);
            idle(d);
        }
    }
    if (!c.unsupported.empty()) actors.note(c.unsupported);
}

}  // namespace evermore

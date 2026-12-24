#include "scene/steering.h"

#include "core/bytes.h"
#include "re/optional.h"
#include "scene/actors.h"
#include "scene/figure_ram.h"

namespace evermore {

using namespace actors;
using script::u16;

namespace {
// $3C12 + X
constexpr std::uint16_t kFlagNear = 0x1000;      // Folge genügt ein Abstand unter 2 Zellen ($8FA6FF)
constexpr std::uint16_t kFlagDirect = 0x0200;    // geradewegs aufs Ziel $3C1C/$3C1E ($8FAA84)
constexpr std::uint16_t kFlagsWalk = 0x0230;     // $8FAA84: Bit 9 und die Ankunftsbits 4-5
constexpr std::uint16_t kStateHeld = 0x0020;     // +$10 Bit 5: steht, die Steuerung geht nicht an Tasten
constexpr std::uint16_t kStateSteered = 0x0800;  // +$10 Bit 11: $8F9BC6
constexpr std::uint16_t kRunClear = 0xF7FF;      // +$14 Bit 11 (rennen) aus ($8FA8B3)
constexpr std::uint16_t kTrailPoint = 3;         // Zelle x, Zelle y, Ebene
constexpr std::uint16_t kTrailBytes = 0x2D;      // $8FA84B: kein Punkt dazu, wenn die Spur voll ist
constexpr std::uint16_t kMaxStepShort = 0xFFF0;  // $8F9DEC: kürzere Reste werden die Schrittweite
}  // namespace

void FigureRef::set(ActorWord w, std::uint16_t v) {
    const auto at = static_cast<std::size_t>(w);
    if (block_) return block_->set_word(at, v);
    write_u16(wram_, address_ + at, v);
}

std::uint16_t FigureRef::word(std::size_t at) const {
    return block_ ? block_->word(at) : peek_u16(wram_, address_ + at);
}

std::uint16_t ControlBlocks::r16(unsigned a) const {
    return peek_u16(m_, a & 0xFFFF);
}

void ControlBlocks::w16(unsigned a, std::uint16_t v) {
    write_u16(m_, a & 0xFFFF, v);
}

void ControlBlocks::note(const char* where) {
    if (unsupported.empty()) unsupported = where;
}

std::uint16_t ControlBlocks::claim(FigureRef& f, ActorWord slot, std::uint16_t x, bool from_free) {
    // $8F987C ($8F983B): aus der Freiliste ausgehängt, Halter und Feld der Figur gesetzt, DP $4E = x ($8F9884,
    // $8F9846), Merker leer, Folge auf die Figur.
    if (from_free) w16(kControlFree, r16(kControlLink + x));
    w16(kControlUsed + x, f.address());
    f.set(slot, x);
    use(x);
    w16(kFollowFlags + x, 0);
    reset_follow(f, x);
    return x;
}

std::uint16_t ControlBlocks::use(std::uint16_t x) {
    w16(figure_ram::kDpControl, x);
    return x;
}

std::uint16_t ControlBlocks::take_motion(FigureRef& f) {
    // $8F9866
    const std::uint16_t own = f.get(ActorWord::Attached2);
    if (!negative16(own)) return use(own);
    {
        const std::uint16_t x = r16(kControlFree);
        if (!negative16(x)) return claim(f, ActorWord::Attached2, x, true);
    }
    // $8F988F: kein freier Block; genommen wird der erste, den sein Halter als +$6A führt (der verliert ihn).
    for (std::uint16_t x = 0; x != kControlBlocksEnd; x = u16(x + kControlStep)) {
        const std::uint16_t holder = r16(kControlUsed + x);
        if (r16(holder + w(ActorWord::Attached1)) != x) continue;
        w16(holder + w(ActorWord::Attached1), 0xFFFF);
        return claim(f, ActorWord::Attached2, x, false);
    }
    return 0xFFFF;
}

std::uint16_t ControlBlocks::take_path(FigureRef& f) {
    // $8F9828
    const std::uint16_t own = f.get(ActorWord::Attached1);
    if (!negative16(own)) return use(own);
    const std::uint16_t x = r16(kControlFree);
    if (negative16(x)) return use(0xFFFF);
    return claim(f, ActorWord::Attached1, x, true);
}

void ControlBlocks::walk_to(FigureRef& f, std::uint16_t slot, std::uint16_t tx, std::uint16_t ty,
                            re::optional<std::uint8_t> trail) {
    // $8FAA84 (Ebene des Ziels $44 = 0) bzw. $8FAA33 (Ebene am Ziel), dann $8FA75B: Ziel in Pixeln und als Zelle
    // ($3BF9 Wort, $3BFA und $3BFB als Byte darüber), $3C16 = 0, $8FA6D4.
    const std::uint16_t x = take_motion(f);
    if (negative16(x)) return;
    w16(kMotionWaitBits + x, 0);
    w16(kMotionWaitSlot + x, slot);
    aim_point(x, tx, ty, trail.value_or(0));
    if (!trail) w16(kFollowFlags + x, u16(r16(kFollowFlags + x) | kFlagsWalk));
    f.set(ActorWord::State, u16(f.get(ActorWord::State) | kStateHeld));
    f.set(ActorWord::Behaviour, 0);
    // $8FAA6A: über die Spur und schon auf der Zielzelle: gleich fertig.
    if (trail && f.get(ActorWord::CellPos) == r16(kFollowAt + x) && (f.get(ActorWord::Level) & 0xFF) == *trail)
        stop_motion(f);
}

void ControlBlocks::aim_point(std::uint16_t x, std::uint16_t tx, std::uint16_t ty, std::uint8_t level) {
    w16(kTargetX + x, tx);
    w16(kFollowAt + x, u16(tx >> 4));
    w16(kTargetY + x, ty);
    m_[u16(kFollowAt + 1 + x)] = static_cast<std::uint8_t>(ty >> 4);
    m_[u16(kFollowAt + 2 + x)] = level;
    w16(kMotionStep + x, 0);
    follow_check(x);
}

void ControlBlocks::free_block(std::uint16_t x) {
    // $8F98C7
    w16(kControlUsed + x, 0);
    w16(kControlLink + x, r16(kControlFree));
    w16(kControlFree, x);
}

void ControlBlocks::release(FigureRef& f) {
    // $8F98AF
    const std::uint16_t x = f.get(ActorWord::Attached1);
    if (negative16(x)) return;
    free_block(x);
    f.set(ActorWord::Attached1, 0xFFFF);
}

void ControlBlocks::drop_motion(FigureRef& f) {
    const std::uint16_t x = f.get(ActorWord::Attached2);
    if (negative16(x)) return;
    free_block(x);
    f.set(ActorWord::Attached2, 0xFFFF);
}

void ControlBlocks::stop_motion(FigureRef& f) {
    // $8FA893, das Wecken über $8CD3D9.
    const std::uint16_t x = f.get(ActorWord::Attached2);
    if (!negative16(x)) {
        if (const std::uint16_t bits = r16(kMotionWaitBits + x)) script::wake_slot(m_, r16(kMotionWaitSlot + x), bits);
        free_block(x);
        f.set(ActorWord::Attached2, 0xFFFF);
    }
    f.set(ActorWord::Flags14, f.get(ActorWord::Flags14) & kRunClear);
}

void ControlBlocks::reset_follow(FigureRef& f, std::uint16_t x) {
    // $8F98E8: ein Punkt, die Zelle der Figur; zwei überlappende Wortzugriffe wie im Original ($3BCA = Wort ab dem
    // Byte vor der Ebene, dann $3BC9 = +$62).
    w16(kFollowWrite + x, x);
    w16(kFollowRead + x, u16(x + kTrailPoint));
    w16(kFollowCount + x, 0);
    w16(kTrailLevel + x, f.word(w(ActorWord::Level) - 1u));
    w16(kControlLink + x, f.get(ActorWord::CellPos));
    w16(kFollowLast + x, 0xFFFF);
    w16(kFollowFlags + x, r16(kFollowFlags + x) & kFlagNear);
    follow_check(x);
}

void ControlBlocks::follow_check(std::uint16_t x) {
    // $8FA6D4: mit Bit 12 genügt ein Abstand unter 2 je Achse (Bytevergleich).
    const std::uint16_t y = r16(kFollowRead + x);
    const std::uint16_t flags = r16(kFollowFlags + x);
    bool on_point;
    if (!(flags & kFlagNear)) {
        on_point = r16(kTrailPrev + y) == r16(kFollowAt + x) && r16(kTrailPrev + 1u + y) == r16(kFollowAt + 1u + x);
    } else {
        const auto near = [&](unsigned a, unsigned b) {
            return static_cast<std::uint8_t>(m_[u16(a + y)] - m_[u16(b + x)] + 1) < 3;
        };
        on_point = near(kTrailPrev, kFollowAt) && near(kTrailPrev + 1u, kFollowAt + 1u);
    }
    w16(kFollowFlags + x, on_point ? u16(flags | 0x0030) : u16(flags & 0xFFEF));
}

void ControlBlocks::arrive(FigureRef& f, std::uint16_t x) {
    // $8FA871: am Ziel. Der Bewegungsblock endet ($8FA893), jeder andere schrumpft auf einen Punkt, die Zelle.
    if (x == f.get(ActorWord::Attached2)) return stop_motion(f);
    w16(kFollowRead + x, u16(x + kTrailPoint));
    w16(kFollowCount + x, 0xFFFF);
    const std::uint16_t cell = f.get(ActorWord::CellPos);
    w16(kControlLink + x, cell);
    w16(kTrailLevel + x, u16(cell >> 8 | (f.get(ActorWord::Level) & 0xFF) << 8));
}

void ControlBlocks::moved(FigureRef& f, std::uint16_t x) {
    // $8FA784, davor $8FC2E4: DP $4E = x
    use(x);
    if (r16(kFollowFlags + x) & kFlagDirect) {
        if (r16(kTargetX + x) == f.get(ActorWord::X) && r16(kTargetY + x) == f.get(ActorWord::Y)) arrive(f, x);
        return;
    }
    const std::uint16_t cell = f.get(ActorWord::CellPos);
    if ((f.get(ActorWord::Level) & 0xFF) == m_[u16(kFollowAt + 2 + x)] && cell == r16(kFollowAt + x))
        return arrive(f, x);
    if (u16(x + kTrailPoint) >= r16(kFollowRead + x)) return reset_follow(f, x);
    if (cell == r16(kControlLink + x)) return;
    if (cell == r16(kControlLink + kTrailPoint + x)) {
        drop_point(x, x);
        if (r16(kFollowWrite + x) != x) w16(kFollowWrite + x, u16(r16(kFollowWrite + x) - kTrailPoint));
        return;
    }
    trail_step(f, x);
}

void ControlBlocks::trail_step(FigureRef& f, std::uint16_t x) {
    // $8FA7F0: der erste Punkt rückt eine Zelle auf den zweiten zu; liegt er dann auf der Figur, wird er ihre Zelle
    // mit Ebene. Sonst prüft $8F9E74 den Schritt von der Figur zum ersten Punkt und die Spur bekommt ihre Zelle davor.
    const auto toward = [](std::uint8_t a, std::uint8_t b) {
        return static_cast<std::uint8_t>(a == b ? a : (a > b ? a - 1 : a + 1));
    };
    const std::uint8_t px = toward(m_[u16(kControlLink + x)], m_[u16(kControlLink + kTrailPoint + x)]);
    const std::uint8_t py = toward(m_[u16(kControlLink + 1 + x)], m_[u16(kControlLink + kTrailPoint + 1 + x)]);
    const std::uint16_t cell = f.get(ActorWord::CellPos);
    if (u16(px | py << 8) == cell) {
        w16(kControlLink + x, cell);
        w16(kTrailLevel + x, u16(cell >> 8 | (f.get(ActorWord::Level) & 0xFF) << 8));
        return;
    }
    if (!path_) return note("Spur ohne Karte ($8F9E74)");
    const PathCell first = point(x);
    PathCell at{static_cast<std::uint8_t>(cell), static_cast<std::uint8_t>(cell >> 8),
                static_cast<std::uint8_t>(f.get(ActorWord::Level))};
    const Heading back = heading(static_cast<std::uint8_t>(first.x - at.x), static_cast<std::uint8_t>(first.y - at.y));
    if (!walker(f.address()).one(at, back.direction) || at.x != first.x || at.y != first.y ||
        u16(x + kTrailBytes) < r16(kFollowRead + x))
        return reset_follow(f, x);
    insert_point(x, x);
    w16(kTrailLevel + x, f.word(w(ActorWord::Level) - 1u));
    w16(kControlLink + x, cell);
    w16(kFollowWrite + x, x);
    w16(kFollowCount + x, 0);
    smooth_setup(x);
}

void ControlBlocks::steer(FigureRef& f, std::uint16_t x) {
    // $8F9BC6: +$10 Bit 11 bleibt auf dem geraden Weg stehen.
    f.set(ActorWord::State, u16(f.get(ActorWord::State) | kStateSteered));
    follow_trail(f, x);
}

bool ControlBlocks::face_point(FigureRef& f, std::uint16_t tx, std::uint16_t ty) {
    // Richtung aus den Vorzeichen von dx und dy (0 oben, 2 oben rechts, ... $0E oben links), Rest auf der Achse bzw.
    // der kleinere der beiden. Der Übertrag: auf einer Achse der von tx - x, sonst |dx| >= |dy|.
    const std::uint16_t dx = u16(tx - f.get(ActorWord::X));
    const std::uint16_t dy = u16(ty - f.get(ActorWord::Y));
    const bool no_borrow = tx >= f.get(ActorWord::X);
    if (dx == 0 && dy == 0) {
        f.set(ActorWord::MaxStep, 0);
        return no_borrow;
    }
    // Richtung je Lage: Zeile dx (negativ, 0, positiv), Spalte dy (negativ, 0, positiv).
    constexpr std::uint16_t kFacing[3][3] = {{0x0E, 0x0C, 0x0A}, {0x00, 0x00, 0x08}, {0x02, 0x04, 0x06}};
    const auto sign = [](std::uint16_t v) { return v == 0 ? 1 : (negative16(v) ? 0 : 2); };
    f.set(ActorWord::Facing, kFacing[sign(dx)][sign(dy)]);
    const std::uint16_t ax = abs16(dx), ay = abs16(dy);
    std::uint16_t rest;
    if (dx == 0)
        rest = ay;
    else if (dy == 0)
        rest = ax;
    else
        rest = cmp_negative(ax, ay) ? ax : ay;
    if (!(rest & kMaxStepShort)) f.set(ActorWord::MaxStep, rest);
    return (dx != 0 && dy != 0) ? ax >= ay : no_borrow;
}

std::uint16_t ControlBlocks::wait_bits(FigureRef& f, std::uint16_t slot) {
    // $8CD636: auf die eigene Bewegung der Figur (Bit 4 aus $8FA893), sonst auf das Ende ihrer Animation (Bit 5 über
    // +$88/+$8A, Animationsbefehl $53), wenn sie eine hat und kein Skript darauf wartet.
    const std::uint16_t x = f.get(ActorWord::Attached2);
    if (!negative16(x) && r16(kMotionWaitSlot + x) == slot) {
        constexpr std::uint16_t kMotionBit = 0x10;
        w16(kMotionWaitBits + x, kMotionBit);
        return kMotionBit;
    }
    const std::uint16_t st = f.get(ActorWord::State);
    if (!(st & 0x0100) || !(st & 0x0040) || (st & 0x2001) || f.get(ActorWord::ScriptCall) != 0) return 0;
    constexpr std::uint16_t kAnimBit = 0x20;
    f.set(ActorWord::ScriptCall, slot);
    f.set(ActorWord::ScriptArg, kAnimBit);
    return kAnimBit;
}

void ScriptSteering::steer(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) {
    const PathContext path = actors.path_context();
    ControlBlocks c(actors.wram(), &path);
    FigureRef f(actors.wram(), actor, &block);
    c.steer(f, control);
    if (!c.unsupported.empty()) actors.note(c.unsupported);
}

void ScriptSteering::moved(FieldActors& actors, std::uint16_t actor, ActorBlock& block, std::uint16_t control) {
    const PathContext path = actors.path_context();
    ControlBlocks c(actors.wram(), &path);
    FigureRef f(actors.wram(), actor, &block);
    c.moved(f, control);
    if (!c.unsupported.empty()) actors.note(c.unsupported);
}

}  // namespace evermore

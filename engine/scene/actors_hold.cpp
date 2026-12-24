// Figuren anhalten und freigeben ($2A-$2D, $BC-$C1) und zueinander drehen ($70, $71) in den Ereignisskripten.
#include "scene/actors.h"

namespace evermore {

using script::u16;
using script::Vm;
using namespace actors;

namespace {

constexpr std::uint16_t kState = w(ActorWord::State), kFlags = w(ActorWord::Flags);
constexpr std::uint16_t kX = w(ActorWord::X), kY = w(ActorWord::Y), kFacing = w(ActorWord::Facing);
constexpr std::uint16_t kFollow98 = w(ActorWord::Attached3);

// $8FCD0D: Steuerblock frei, +$10 Bit 5 (steht).
void hold(ActorEngine& a, Vm& v, std::uint16_t e) {
    a.release_control(v, e);
    v.w16(e + kState, u16(v.r16(e + kState) | 0x0020));
}

// $8FCCE2: Bewegung beendet, Bits 0/5 in +$10 und 8/9 in +$12 aus, Folge von Junge und Hund auf die Figur.
void let_go(ActorEngine& a, Vm& v, std::uint16_t e) {
    a.stop_motion(v, e);
    v.w16(e + kState, v.r16(e + kState) & 0xDFDE);
    v.w16(e + kFlags, v.r16(e + kFlags) & 0xFCFF);
    v.w16(e + w(ActorWord::Behaviour), 0);
    if (e >= kBoy && !negative16(v.r16(e + kFollow98))) a.reset_follow(v, e, v.r16(e + kFollow98));
}

// $8CDF1A/$8CDEC4: Bit 3 die Figur des Skripts (Slot +$0D), Bit 0 Junge, Bit 1 Hund.
template <typename F>
void masked(Vm& v, unsigned mask, const F& f) {
    if (mask & 8)
        if (const std::uint16_t e = v.r16(v.slot() + script::kSlotEntity)) f(v, e);
    if (mask & 1) f(v, kBoy);
    if (mask & 2) f(v, kDog);
}

// Anhalten: $2A (Figur), $BC/$BE/$C0 (feste Maske 1/2/3), $2C (Maske als Operandbyte).
void install_hold(Vm& vm, ActorEngine& a) {
    const auto stop = [&a](Vm& v, std::uint16_t e) { hold(a, v, e); };
    vm.set_op(0x2A, [stop](Vm& v) {  // Figur anhalten ($8CDF50)
        stop(v, v.expr());
        return true;
    });
    for (const auto kv : {std::make_pair(0xBC, 1u), std::make_pair(0xBE, 2u), std::make_pair(0xC0, 3u)}) {
        const auto& op = kv.first;
        const auto& mask = kv.second;
        vm.set_op(static_cast<std::uint8_t>(op), [stop, mask](Vm& v) {
            masked(v, mask, stop);
            return true;
        });
    }
    vm.set_op(0x2C, [stop](Vm& v) {  // $8CDF13: Maske als Operandbyte
        masked(v, v.fetch8(), stop);
        return true;
    });
}

// Freigeben: $2B (Figur), $BD/$BF/$C1 (feste Maske 1/2/3), $2D (Maske als Operandbyte).
void install_release(Vm& vm, ActorEngine& a) {
    const auto release = [&a](Vm& v, std::uint16_t e) { let_go(a, v, e); };
    vm.set_op(0x2B, [release](Vm& v) {  // Figur freigeben ($8CDEFA)
        release(v, v.expr());
        return true;
    });
    for (const auto kv : {std::make_pair(0xBD, 1u), std::make_pair(0xBF, 2u), std::make_pair(0xC1, 3u)}) {
        const auto& op = kv.first;
        const auto& mask = kv.second;
        vm.set_op(static_cast<std::uint8_t>(op), [release, mask](Vm& v) {
            masked(v, mask, release);
            return true;
        });
    }
    vm.set_op(0x2D, [release](Vm& v) {  // $8CDEBD: Maske als Operandbyte
        masked(v, v.fetch8(), release);
        return true;
    });
}

// $70 FACE_ENT / $71 FACE_EACH ($8CE30E/$8CE31E, Unterprogramm $8CE334): die erste Figur schaut zur zweiten, bei $71
// schaut die zweite in die Gegenrichtung. Der größere Abstand entscheidet, bei Gleichstand die Senkrechte.
std::uint16_t face_to(Vm& v, std::uint16_t who, std::uint16_t target) {
    const int dx = static_cast<std::int16_t>(v.r16(who + kX) - v.r16(target + kX));
    const int dy = static_cast<std::int16_t>(v.r16(who + kY) - v.r16(target + kY));
    const int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    const std::uint16_t facing = ay >= ax ? (dy >= 0 ? 0 : 8) : (dx >= 0 ? 0x0C : 4);
    v.w16(who + kFacing, facing);
    return facing;
}

void install_face(Vm& vm) {
    vm.set_op(0x70, [](Vm& v) {
        const std::uint16_t who = v.expr(), target = v.expr();
        face_to(v, who, target);
        return true;
    });
    vm.set_op(0x71, [](Vm& v) {
        const std::uint16_t who = v.expr(), target = v.expr();
        v.w16(target + kFacing, face_to(v, who, target) ^ 8);
        return true;
    });
}

}  // namespace

void release_figure(script::Vm& vm, ActorEngine& engine, std::uint16_t entity) {
    let_go(engine, vm, entity);
}

void install_hold_ops(Vm& vm, ActorEngine& engine) {
    install_hold(vm, engine);
    install_release(vm, engine);
    install_face(vm);
}

}  // namespace evermore

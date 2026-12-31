// Hold and release figures ($2A-$2D, $BC-$C1), and turn them toward each other ($70, $71) in event scripts.
#include "scene/actors.h"

namespace evermore {

using script::u16;
using script::Vm;
using namespace actors;

namespace {

constexpr std::uint16_t kState = w(ActorWord::State), kFlags = w(ActorWord::Flags);
constexpr std::uint16_t kX = w(ActorWord::X), kY = w(ActorWord::Y), kFacing = w(ActorWord::Facing);
constexpr std::uint16_t kFollow98 = w(ActorWord::Attached3);

// $8FCD0D: free the control block, +$10 bit 5 (standing).
void hold(ActorEngine& a, Vm& v, std::uint16_t e) {
    a.release_control(v, e);
    v.w16(e + kState, u16(v.r16(e + kState) | 0x0020));
}

// $8FCCE2: stop movement, clear bits 0/5 in +$10 and 8/9 in +$12, and make Boy and Dog follow this figure.
void let_go(ActorEngine& a, Vm& v, std::uint16_t e) {
    a.stop_motion(v, e);
    v.w16(e + kState, v.r16(e + kState) & 0xDFDE);
    v.w16(e + kFlags, v.r16(e + kFlags) & 0xFCFF);
    v.w16(e + w(ActorWord::Behaviour), 0);
    if (e >= kBoy && !negative16(v.r16(e + kFollow98))) a.reset_follow(v, e, v.r16(e + kFollow98));
}

// $8CDF1A/$8CDEC4: bit 3 selects the script's figure (slot +$0D), bit 0 Boy, and bit 1 Dog.
template <typename F>
void masked(Vm& v, unsigned mask, const F& f) {
    if (mask & 8)
        if (const std::uint16_t e = v.r16(v.slot() + script::kSlotEntity)) f(v, e);
    if (mask & 1) f(v, kBoy);
    if (mask & 2) f(v, kDog);
}

// Hold: $2A (figure), $BC/$BE/$C0 (fixed mask 1/2/3), $2C (mask as operand byte).
void install_hold(Vm& vm, ActorEngine& a) {
    const auto stop = [&a](Vm& v, std::uint16_t e) { hold(a, v, e); };
    vm.set_op(0x2A, [stop](Vm& v) {  // hold figure ($8CDF50)
        stop(v, v.expr());
        return true;
    });
    for (const auto [op, mask] : {std::pair{0xBC, 1u}, std::pair{0xBE, 2u}, std::pair{0xC0, 3u}})
        vm.set_op(static_cast<std::uint8_t>(op), [stop, mask](Vm& v) {
            masked(v, mask, stop);
            return true;
        });
    vm.set_op(0x2C, [stop](Vm& v) {  // $8CDF13: mask as operand byte
        masked(v, v.fetch8(), stop);
        return true;
    });
}

// Release: $2B (figure), $BD/$BF/$C1 (fixed mask 1/2/3), $2D (mask as operand byte).
void install_release(Vm& vm, ActorEngine& a) {
    const auto release = [&a](Vm& v, std::uint16_t e) { let_go(a, v, e); };
    vm.set_op(0x2B, [release](Vm& v) {  // release figure ($8CDEFA)
        release(v, v.expr());
        return true;
    });
    for (const auto [op, mask] : {std::pair{0xBD, 1u}, std::pair{0xBF, 2u}, std::pair{0xC1, 3u}})
        vm.set_op(static_cast<std::uint8_t>(op), [release, mask](Vm& v) {
            masked(v, mask, release);
            return true;
        });
    vm.set_op(0x2D, [release](Vm& v) {  // $8CDEBD: mask as operand byte
        masked(v, v.fetch8(), release);
        return true;
    });
}

// $70 FACE_ENT / $71 FACE_EACH ($8CE30E/$8CE31E, subroutine $8CE334): the first figure faces the second; for $71,
// the second faces the opposite direction. The larger distance determines the direction; vertical wins ties.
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

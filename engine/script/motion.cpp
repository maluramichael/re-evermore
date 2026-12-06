#include "script/motion.h"

#include "script/memory.h"

namespace evermore::script {

namespace {
constexpr std::uint16_t kMotionFree = 0x3BC7;  // Kopf der Freiliste der Steuerblöcke
constexpr std::uint16_t kMotionLink = 0x3BC9;  // je Block: nächster freier (und Lagewort der Spur, $8F98E8)
constexpr std::uint16_t kMotionUsed = 0x3C14;
constexpr std::uint16_t kMotionWaitSlot = 0x3C18, kMotionWaitBits = 0x3C1A;  // Skript, das auf die Bewegung wartet
constexpr std::uint16_t kFollowRead = 0x3BFF, kFollowWrite = 0x3C01, kFollowLast = 0x3BFC, kFollowCount = 0x3C10;
constexpr std::uint16_t kFollowFlags = 0x3C12, kFollowAt = 0x3BF9;
constexpr std::uint16_t kFigControl = 0x6A, kFigMotion = 0x6C, kFigFollow = 0x98;

std::uint16_t at(std::uint16_t base, std::uint16_t x) {
    return u16(base + x);
}

bool negative(std::uint16_t v) {
    return v & 0x8000;
}

// $8FA6D4: steht die Figur noch auf dem letzten Punkt der Spur (Lesestelle $3BFF), Bits 4-5 in $3C12, sonst Bit 4
// aus. Mit Bit 12 genügt ein Abstand unter 2 Pixeln je Achse (Bytevergleich).
void follow_check(Vm& vm, std::uint16_t x) {
    const std::uint16_t y = vm.r16(at(kFollowRead, x));
    const std::uint16_t flags = vm.r16(at(kFollowFlags, x));
    bool on_point;
    if (!(flags & 0x1000)) {
        on_point = vm.r16(at(0x3BC6, y)) == vm.r16(at(kFollowAt, x)) &&
                   vm.r16(at(0x3BC7, y)) == vm.r16(at(u16(kFollowAt + 1), x));
    } else {
        const auto near = [&](std::uint16_t a, std::uint16_t b) {
            return static_cast<std::uint8_t>(vm.mem[at(a, y)] - vm.mem[at(b, x)] + 1) < 3;
        };
        on_point = near(0x3BC6, kFollowAt) && near(0x3BC7, u16(kFollowAt + 1));
    }
    vm.w16(at(kFollowFlags, x), on_point ? u16(flags | 0x0030) : u16(flags & 0xFFEF));
}
}  // namespace

void free_motion_block(Vm& vm, std::uint16_t x) {
    vm.w16(at(kMotionUsed, x), 0);
    vm.w16(at(kMotionLink, x), vm.r16(kMotionFree));
    vm.w16(kMotionFree, x);
}

void release_control(Vm& vm, std::uint16_t fig) {
    const std::uint16_t x = vm.r16(fig + kFigControl);
    if (negative(x)) return;
    free_motion_block(vm, x);
    vm.w16(fig + kFigControl, 0xFFFF);
}

void stop_motion(Vm& vm, std::uint16_t fig) {
    const std::uint16_t x = vm.r16(fig + kFigMotion);
    if (!negative(x)) {
        if (const std::uint16_t bits = vm.r16(at(kMotionWaitBits, x))) {
            const std::uint16_t slot = vm.r16(at(kMotionWaitSlot, x));
            vm.w16(slot + 0x09u, u16(vm.r16(slot + 0x09u) | bits));
        }
        free_motion_block(vm, vm.r16(fig + kFigMotion));
        vm.w16(fig + kFigMotion, 0xFFFF);
    }
    vm.w16(fig + 0x14u, vm.r16(fig + 0x14u) & 0xF7FF);
}

void reset_follow(Vm& vm, std::uint16_t fig, std::uint16_t x) {
    vm.w16(at(kFollowWrite, x), x);
    vm.w16(at(kFollowRead, x), u16(x + 3));
    vm.w16(at(kFollowCount, x), 0);
    // Zwei überlappende Wortzugriffe wie im Original: $3BCA = +$17, dann $3BC9 = +$62 (oberes Byte über $3BCA).
    vm.w16(at(0x3BCA, x), vm.r16(fig + 0x17u));
    vm.w16(at(kMotionLink, x), vm.r16(fig + 0x62u));
    vm.w16(at(kFollowLast, x), 0xFFFF);
    vm.w16(at(kFollowFlags, x), vm.r16(at(kFollowFlags, x)) & 0x1000);
    follow_check(vm, x);
}

void install_motion_ops(Vm& vm) {
    // $8FCD0D: Steuerblock frei, +$10 Bit 5 (steht).
    const auto hold = [](Vm& v, std::uint16_t fig) {
        release_control(v, fig);
        v.w16(fig + 0x10u, v.r16(fig + 0x10u) | 0x0020);
    };
    vm.set_op(0x2A, [hold](Vm& v) {  // Figur anhalten ($8CDF50)
        hold(v, v.expr());
        return true;
    });
    vm.set_op(0xC0, [hold](Vm& v) {  // Junge und Hund anhalten ($8CDF0E, Bits 1 und 2)
        hold(v, kBoyEntity);
        hold(v, kDogEntity);
        return true;
    });
    vm.set_op(0x2B, [](Vm& v) {  // Figur freigeben ($8CDEFA, $8FCCE2)
        const std::uint16_t fig = v.expr();
        stop_motion(v, fig);
        v.w16(fig + 0x10u, v.r16(fig + 0x10u) & 0xDFDE);
        v.w16(fig + 0x12u, v.r16(fig + 0x12u) & 0xFCFF);
        v.w16(fig + 0x78u, 0);
        if (fig >= kBoyEntity && !negative(v.r16(fig + kFigFollow))) reset_follow(v, fig, v.r16(fig + kFigFollow));
        return true;
    });
    // Gesichter ($8CE2E0-$8CE302): +$22 = 0 (Norden), 4 (Osten), 8 (Süden), $0C (Westen).
    for (const auto [op, facing] :
         {std::pair{0x74, 0x0}, std::pair{0x77, 0x4}, std::pair{0x75, 0x8}, std::pair{0x76, 0xC}}) {
        vm.set_op(static_cast<std::uint8_t>(op), [facing](Vm& v) {
            v.w16(v.expr() + 0x22u, static_cast<std::uint16_t>(facing));
            return true;
        });
    }
}

}  // namespace evermore::script

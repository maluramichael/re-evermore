// The random draws each figure pass makes before processing figures: timer $0E9A ($8FDBDE), delayed-pass counter
// ($8FDBFD), and draw $8FDC7A, which searches for a sniffing point for the Dog. Order and carry matter: they shift all
// later figure rolls. The spawner ring ($8FDD65, actors_spawner.cpp) also runs here and carries into the timer. Each
// pass then checks six side characters for visibility ($8FDC4F).
#include "scene/actors.h"
#include "scene/figure_ram.h"

#include "core/bytes.h"
#include "script/memory.h"
#include "script/vm.h"

namespace evermore {

using script::u16;
using script::Vm;
using namespace actors;
using namespace figure_ram;

namespace {

constexpr std::uint16_t kTimerWait = 0x0E9A, kTimerValue = 0x0E98;
constexpr std::uint16_t kPointReach = 0x80;  // beyond this distance the Dog gives up on the point
constexpr std::uint16_t kScent = 0x8000;     // collision word with bits 8-11 removed: bit 15
constexpr std::uint16_t kScentCross = 0x0200;
constexpr int kSightsPerPass = 6;  // $8FDC4F
// +$10: in the active chain or waiting list; remains even when out of view
constexpr std::uint16_t kListActive = 0x0100, kListWaiting = 0x0200, kStayActive = 0x0030;

// $8FDC82, $8FDD0D: there is something to sniff here.
bool sniffable(std::uint16_t attr) {
    if (!(attr & kAttrCross)) return (attr & kScent) != 0;
    return ((attr ^ kScentCross) & kAttrCross) == 0;
}

// $8FDC7A-$8FDCCC: the Dog gives up a set point if there is nothing to sniff there or it is too far away. true means
// it is heading to the point, so no draw is made. Otherwise carry receives the carry from the draw.
bool on_the_way(Vm& vm, const CollisionGrid& map, bool& carry) {
    if (vm.r16(kSniffSet) == 0) return false;
    if (!sniffable(map.attribute(vm.r16(kSniffCell) / 2))) {
        vm.w16(kSniffSet, 0);
        return false;
    }
    for (const auto& [word, point] : {std::pair{ActorWord::X, kSniffX}, std::pair{ActorWord::Y, kSniffY}}) {
        const std::uint16_t gap = abs16(u16(vm.r16(kDog + w(word)) - vm.r16(point)));
        carry = gap >= kPointReach;
        if (!cmp_negative(gap, kPointReach)) {
            vm.w16(kSniffSet, 0);
            return false;
        }
    }
    const std::uint16_t behaviour = vm.r16(kDog + w(ActorWord::Behaviour));
    carry = behaviour >= kDogToSniff;
    return behaviour == kDogToSniff;
}

// $8FDCD3: choose a cell at most 8 cells horizontally and vertically from the Dog; if suitable, make it the point.
void pick_point(Vm& vm, const CollisionGrid& map, std::uint16_t roll, bool carry) {
    const std::uint16_t cell = vm.r16(kDog + w(ActorWord::CellPos));
    // 8-bit additions including the draw carry, the LSR carry, and the first addition's carry.
    const auto offset = [](unsigned at, unsigned add, bool c) {
        const unsigned sum = at + add + (c ? 1u : 0u);
        return (sum & 0xFF) + 0xF8 + (sum > 0xFF ? 1u : 0u);
    };
    const unsigned first = offset(cell & 0xFF, roll & 0x0F, carry);
    const unsigned x = first & 0xFF;
    if (x >= static_cast<unsigned>(map.width & 0xFF)) return;
    const unsigned high = (roll >> 8) & 0x1F;
    const unsigned y = offset(cell >> 8, high >> 1, (high & 1) != 0) & 0xFF;
    if (y >= static_cast<unsigned>(map.height & 0xFF)) return;
    const unsigned index = y * (map.width & 0xFF) + x;
    const std::uint16_t attr = map.attribute(static_cast<int>(index));
    if (!sniffable(attr)) return;
    const std::uint16_t px = u16(x * 16 + 8), py = u16(y * 16 + 8);
    vm.w16(kSniffCell, u16(index * 2));
    vm.w16(kSniffX, px);
    vm.w16(kSniffY, py);
    // The original reads the level here from the point still in DP $46/$48; the engine uses the point's level.
    vm.w16(kSniffLevel, cell_level(attr));
    vm.w16(kSniffSet, 1);
}

}  // namespace

bool ActorEngine::lag_carry(Vm& vm, int frames) {
    // $8FDBFD: count passes with and without delay; the last check's carry goes into random draw $8FDCCF ($8FDC7A).
    // On the third delayed pass in a row, the game sets limit $1078 to the active figure count once there are at least
    // five (title scene pass $4D0, frame 1750).
    bool carry = false;
    if (frames == 1) {
        vm.w16(kLagPasses, 0);
        vm.w16(kSmoothPasses, u16(vm.r16(kSmoothPasses) + 1));
        if (vm.r16(kSmoothPasses) >= 0x0708) {
            carry = vm.r16(kActiveLimit) >= 6;
            if (!carry) vm.w16(kActiveLimit, u16(vm.r16(kActiveLimit) + 1));
        }
    } else {
        vm.w16(kLagPasses, u16(vm.r16(kLagPasses) + 1));
        if (vm.r16(kLagPasses) >= 3) {
            vm.w16(kSmoothPasses, 0);
            vm.w16(kLagPasses, 0);
            const std::uint16_t active = vm.r16(kActiveCount);
            carry = active >= vm.r16(kActiveLimit) || active >= 5;
            if (active < vm.r16(kActiveLimit) && active >= 5) vm.w16(kActiveLimit, active);
        }
    }
    return carry;
}

void ActorEngine::timer_random(Vm& vm) {
    // $8FDBDE: timer $0E9A; when it expires, make two draws for its new duration and $0E98 (height for animation
    // command $44). Both additions include their draw carry; the first also receives the carry from the preceding ring.
    bool carry = spawner_ring(vm);
    const std::uint16_t left = u16(vm.r16(kTimerWait) - 1);
    vm.w16(kTimerWait, left);
    if (!negative16(left)) return;
    const std::uint16_t first = script::random_step(vm.mem, carry);
    vm.w16(kTimerWait, u16((first & 0x00FF) + 0x003C + (carry ? 1 : 0)));
    carry = false;
    const std::uint16_t second = script::random_step(vm.mem, carry);
    vm.w16(kTimerValue, u16((second & 0x01F0) + 0x0100 + (carry ? 1 : 0)));
}

void ActorEngine::sniff_random(Vm& vm, int frames) {
    bool carry = lag_carry(vm, frames);
    const CollisionGrid map = grid ? grid() : CollisionGrid{};
    if (on_the_way(vm, map, carry)) return;
    const std::uint16_t roll = script::random_step(vm.mem, carry);  // $8FDCCF
    pick_point(vm, map, roll, carry);
}

void ActorEngine::pass_random(Vm& vm, int frames) {
    sniff_random(vm, frames);
    sight_ring(vm);
}

// $8FDC4F-$8FDC76: check six side characters per pass for visibility ($8FC3A4), starting at pointer $0EBE.
void ActorEngine::sight_ring(Vm& vm) {
    std::uint16_t e = vm.r16(kSightCursor);
    if (e < kNpcFirst || e >= kBoy) return;  // list not initialized
    for (int i = 0; i < kSightsPerPass; ++i) {
        if (vm.r16(e + w(ActorWord::State)) & (kListActive | kListWaiting)) check_sight(vm, e);
        e = u16(e + kNpcSize);
        if (e >= kBoy) e = kNpcFirst;
    }
    vm.w16(kSightCursor, e);
}

// $8FC40F: without a motion block, with many active figures ($1072 + 2 >= $1078) and without a spawner a figure comes
// into view only within 16 pixels of the picture ($59, $5B).
bool ActorEngine::visible_now(const Vm& vm, std::uint16_t e) {
    if (!negative16(vm.r16(e + w(ActorWord::Attached2)))) return true;
    if (u16(vm.r16(kActiveCount) + 2) < vm.r16(kActiveLimit)) return true;
    if (vm.r16(e + w(ActorWord::Spawner)) != 0) return true;
    const auto inside = [](std::uint16_t d) { return !cmp_negative(d, 0xFFF0) && cmp_negative(d, 0x0110); };
    return inside(u16(vm.r16(e + w(ActorWord::X)) - vm.r16(script::kScrollX))) &&
           inside(u16(vm.r16(e + w(ActorWord::Y)) - vm.r16(script::kScrollY)));
}

// $8FC3A4: a waiting figure enters the viewport and active chain (a dead one without holders is freed); an active
// figure returns to the waiting list when the limit $1078 is reached and it is more than 48 pixels outside the
// viewport.
void ActorEngine::check_sight(Vm& vm, std::uint16_t e) {
    const std::uint16_t state = vm.r16(e + w(ActorWord::State));
    const std::uint16_t hp = vm.r16(e + w(ActorWord::Hp));
    if (!(state & kListActive)) {
        if (hp != 0) return show(vm, e);
        if (vm.r16(e + w(ActorWord::Refs)) == 0) free_npc(vm, e);
        return;
    }
    if ((state & kStayActive) || hp == 0 || vm.r16(kActiveCount) < vm.r16(kActiveLimit)) return;
    if (!negative16(vm.r16(e + w(ActorWord::Attached2)))) return;
    const auto inside = [](std::uint16_t d) { return !cmp_negative(d, 0xFFD0) && cmp_negative(d, 0x0130); };
    if (inside(u16(vm.r16(e + w(ActorWord::X)) - vm.r16(script::kScrollX))) &&
        inside(u16(vm.r16(e + w(ActorWord::Y)) - vm.r16(script::kScrollY))))
        return;
    if (vm.r16(e + w(ActorWord::Spawner)) != 0) return back_to_spawner(vm, e);
    deactivate(vm, e);
}

}  // namespace evermore

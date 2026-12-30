// The spawners ($5DC3): places on a map that make figures at the edge of the picture. How the original does it, with a
// recording: docs/slice/treibsand.md.
#include "scene/actors.h"

#include <utility>

#include "core/bytes.h"
#include "script/memory.h"
#include "script/vm.h"

namespace evermore {

using script::u16;
using script::Vm;
using namespace actors;

namespace {

constexpr int kSpawnersPerPass = 10;  // $8FDD68
constexpr std::uint16_t kSpawnerEnd = kSpawnerFirst + kSpawnerTotal * kSpawnerSize;
// Words of an entry.
constexpr std::uint16_t kFigure = 0x00;  // record of the type in bank $8E
constexpr std::uint16_t kPlaceX = 0x02, kPlaceY = 0x04;
constexpr std::uint16_t kFlags = 0x06;     // state bits of the figure
constexpr std::uint16_t kWaitLeft = 0x08;  // passes until the next figure
constexpr std::uint16_t kWaitBase = 0x0A;  // base of that time
constexpr std::uint16_t kToMake = 0x0C;    // figures still to make
constexpr std::uint16_t kLeash = 0x0E;     // +$40 of the figure
constexpr std::uint16_t kRecordLeash = 0x17;

}  // namespace

void ActorEngine::add_spawner(Vm& vm, std::uint16_t record, std::uint16_t x, std::uint16_t y, std::uint16_t flags) {
    const std::uint16_t at = vm.r16(kSpawnerNext);
    if (at >= kSpawnerEnd) return;  // the original only leaves a note for its debug screen ($8FDE8C)
    const std::uint16_t leash = vm.r16(kSpawnField40);
    const std::pair<std::uint16_t, std::uint16_t> words[] = {
        {kFigure, record},
        {kPlaceX, x},
        {kPlaceY, y},
        {kFlags, flags},
        {kWaitLeft, std::uint16_t{0}},
        {kWaitBase, vm.r16(kSpawnWait)},
        {kToMake, vm.r16(kSpawnCount)},
        {kLeash, negative16(leash) ? record_word(vm, record, kRecordLeash) : leash},
    };
    for (const auto& [word, value] : words) vm.w16(at + word, value);
    vm.w16(kSpawnerNext, u16(at + kSpawnerSize));
}

// $8FDD88-$8FDDE3: does the entry make its figure in this pass? Its waiting time runs down here, by the passes of the
// last lap. carry is the one of the last comparison: it goes into the next random step.
bool ActorEngine::spawner_due(Vm& vm, std::uint16_t at, bool& carry) {
    if (vm.r16(at + kToMake) == 0) return false;
    if (const std::uint16_t left = vm.r16(at + kWaitLeft); left != 0) {
        const std::uint16_t lap = vm.r16(kSpawnerLap);
        carry = left >= lap;
        const std::uint16_t rest = u16(left - lap);
        vm.w16(at + kWaitLeft, negative16(rest) ? std::uint16_t{0} : rest);
        if (!negative16(rest)) return false;
    }
    const auto below = [&carry](std::uint16_t value, std::uint16_t limit) {  // CMP, then BMI or BPL
        carry = value >= limit;
        return cmp_negative(value, limit);
    };
    carry = vm.r16(kActiveCount) >= vm.r16(kActiveLimit);
    if (carry || !below(vm.r16(kNpcCount2), vm.r16(kNpcLimit))) return false;
    // At most 48 pixels outside the picture, but not in view: at least 16 outside.
    const std::uint16_t x = u16(vm.r16(at + kPlaceX) - vm.r16(script::kScrollX));
    const std::uint16_t y = u16(vm.r16(at + kPlaceY) - vm.r16(script::kScrollY));
    for (const std::uint16_t d : {x, y})
        if (below(d, 0xFFD0) || !below(d, 0x0130)) return false;
    for (const std::uint16_t d : {y, x})
        if (below(d, 0xFFF0) || !below(d, 0x0110)) return true;
    return false;
}

// $8FDDED: the time to the next figure is random, about half the base to one and a half times of it.
void ActorEngine::spawner_make(Vm& vm, std::uint16_t at, bool carry) {
    vm.w16(at + kToMake, u16(vm.r16(at + kToMake) - 1));
    const int roll = script::random_step(vm.mem, carry) & 0x7F;
    const std::uint16_t base = vm.r16(at + kWaitBase);
    // The multiplier of the PPU takes the base with its sign; $2135 is the product without its low byte.
    const auto part = static_cast<unsigned>(u16((roll * static_cast<std::int16_t>(base)) >> 8)) << 1;
    const unsigned doubled = (part & 0xFFFF) << 1;  // two ASL, the carry of the second goes into the ADC
    vm.w16(at + kWaitLeft, u16(u16((doubled & 0xFFFF) + base + (doubled >> 16)) >> 1));
    constexpr std::uint16_t kNotInChain = 0xFEFF;
    const std::uint16_t e = make_figure(vm, vm.r16(at + kFigure), vm.r16(at + kPlaceX), vm.r16(at + kPlaceY),
                                        vm.r16(at + kFlags) & kNotInChain);
    if (e == 0) return;
    vm.w16(e + w(ActorWord::Spawner), at);
    vm.w16(e + w(ActorWord::Leash), vm.r16(at + kLeash));
}

// $8FDEEB: a figure out of sight goes back into its entry, which makes it again without waiting. A defeated one does
// not come here: its entry stays as it is, so it is gone for this visit.
void ActorEngine::back_to_spawner(Vm& vm, std::uint16_t e) {
    const std::uint16_t at = vm.r16(e + w(ActorWord::Spawner));
    vm.w16(at + kWaitLeft, 0);
    vm.w16(at + kToMake, u16(vm.r16(at + kToMake) + 1));
    free_npc(vm, e);
}

bool ActorEngine::spawner_ring(Vm& vm) {
    vm.w16(kSpawnerLapNow, u16(vm.r16(kSpawnerLapNow) + 1));
    std::uint16_t at = vm.r16(kSpawnerCursor);
    if (at < kSpawnerFirst || at >= kSpawnerEnd) return false;  // the list was never set up
    bool carry = false;
    for (int i = 0; i < kSpawnersPerPass; ++i) {
        at = u16(at + kSpawnerSize);
        carry = at >= kSpawnerEnd;
        if (carry) {
            vm.w16(kSpawnerLap, vm.r16(kSpawnerLapNow));
            vm.w16(kSpawnerLapNow, 0);
            at = kSpawnerFirst;
        }
        vm.w16(kSpawnerCursor, at);
        if (!spawner_due(vm, at, carry)) continue;
        spawner_make(vm, at, carry);  // one figure per pass at most
        // assumption: $90CD19 at the end of $8FB045 leaves the carry of its palette search, set when it finds the row.
        return true;
    }
    return carry;
}

}  // namespace evermore

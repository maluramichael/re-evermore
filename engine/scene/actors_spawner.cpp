// The spawners ($5DC3): places on a map that make figures at the edge of the picture. How the original does it, with a
// recording: docs/slice/treibsand.md.
#include "scene/actors.h"

#include <utility>

#include "core/bytes.h"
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
        if (vm.r16(at + kToMake) != 0) pass_.note("Brutplatz belegt ($8FDD8D)");
    }
    vm.w16(kSpawnerCursor, at);
    return carry;
}

}  // namespace evermore

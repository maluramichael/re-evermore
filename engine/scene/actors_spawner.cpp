// The spawners ($5DC3): places on a map that make figures at the edge of the picture. How the original does it, with a
// recording: docs/slice/treibsand.md.
#include "scene/actors.h"

#include "core/bytes.h"
#include "script/vm.h"

namespace evermore {

using script::u16;
using script::Vm;
using namespace actors;

namespace {

constexpr int kSpawnersPerPass = 10;  // $8FDD68
constexpr std::uint16_t kSpawnerEnd = kSpawnerFirst + kSpawnerTotal * kSpawnerSize;
constexpr std::uint16_t kToMake = 0x0C;  // word of an entry: figures still to make

}  // namespace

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

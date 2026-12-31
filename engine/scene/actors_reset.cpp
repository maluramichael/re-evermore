#include "scene/actors.h"

// Reset the figure engine's lists: new game ($8FB15D), map loader ($8FB1DA), and palette markers ($90CBF4).
// Kept separate from actors.cpp so both files stay below the length limit.
namespace evermore {

using script::u16;
using script::Vm;
using namespace actors;

namespace {
constexpr std::uint16_t kNext = w(ActorWord::Next), kState = w(ActorWord::State);
}  // namespace

void ActorEngine::clear_effects(Vm& vm) {
    // $90D7EE, $90DC44 (projectiles and lightning), $8FDEBE (spawners).
    vm.w16(kFxStop, 0);
    for (int x = kFxClearLast; x >= 0; x -= kFxClearStep) vm.w16(u16(kFxClear + x), 0);
    clear_effect_list(vm.mem);
    vm.w16(kSpawnCount, 1);
    vm.w16(kSpawnWait, 0x0258);
    vm.w16(kSpawnerLap, 0);
    vm.w16(kSpawnerLapNow, 0);
    vm.w16(kSpawnerCursor, kSpawnerFirst);
    vm.w16(kSpawnerNext, kSpawnerFirst);
    for (int k = 0; k < kSpawnerTotal; ++k) vm.w16(u16(kSpawnerFirst + k * kSpawnerSize + 0x0C), 0);
}

void ActorEngine::reset_figures(Vm& vm) {
    // $8FB33F (CHANGE_MAP before the loader): Boy and Dog stop ($8FB385 with standing animations $0A58 and $0AA2),
    // every created side character is freed ($8FB2CF), and effect lists are cleared.
    constexpr std::uint16_t kPartnerHeld = 0x0F46, kBoyStand = 0x0A58, kDogStand = 0x0AA2;
    vm.w16(kPartnerHeld, 0);
    reset_party_member(vm, kBoy, vm.r16(kBoyStand));
    reset_party_member(vm, kDog, vm.r16(kDogStand));
    for (std::uint16_t e = kNpcFirst; e < kBoy && vm.error.empty(); e = u16(e + kNpcSize))
        if (vm.r16(e + kState) & 0x0300) free_npc(vm, e);
    clear_effects(vm);
}

void ActorEngine::reset_party_member(Vm& vm, std::uint16_t e, std::uint16_t entry) {
    // $8FB385
    start_animation(vm, e, entry);
    vm.w16(e + kState, u16((vm.r16(e + kState) & 0xAFBE) | 0x0020));
    vm.w16(e + w(ActorWord::Flags), vm.r16(e + w(ActorWord::Flags)) & 0x2886);
    vm.w16(e + w(ActorWord::Flags14), vm.r16(e + w(ActorWord::Flags14)) & 0xF6DF);
    for (const ActorWord f :
         {ActorWord::Target, ActorWord::Partner, ActorWord::Timer, ActorWord::Timer2, ActorWord::ScriptCall,
          ActorWord::ScriptArg, ActorWord::Talk, ActorWord::Height, ActorWord::Height2, ActorWord::Field76})
        vm.w16(e + w(f), 0);
    vm.w16(e + w(ActorWord::NpcScript), 0xFFFF);
    release_control(vm, e);
    drop_motion(vm, e);
}

void ActorEngine::reset_new(Vm& vm) {
    uploads_.clear();
    // $8FB15D: clear effect lists ($90D7EE, $90DC44, $8FDEBE), zero counters, set home from position, randomize timer
    // $1466 ($8FB23E), empty active chain, link all 30 blocks in order on the free list (block 29 last, +$10 = 0 for
    // blocks 0-28), clear NPC scripts, and free control blocks ($3BC7 = 0, $59, $B2, ..., $FFFF last). $8FB15D does
    // not reset waiting list $3DE1; new game setup ($8F803C) does that itself.
    clear_effects(vm);
    for (const std::uint16_t a : {kNpcCount2, kActiveCount, kWaitingCount, kSpawnField24}) vm.w16(a, 0);
    vm.w16(kSpawnHomeX, 0x8000);
    vm.w16(kSpawnHomeY, 0x8000);
    bool carry = false;  // from the last addition in $8FDEBE
    const std::uint16_t r = script::random_step(vm.mem, carry);
    vm.w16(kIdleTimer, u16((r & 0x07FF) + 0x04B0 + (carry ? 1 : 0)));
    vm.w16(kChain, 0);
    vm.w16(kSightCursor, kNpcFirst);
    vm.w16(kNpcScriptA, 0);
    vm.w16(kNpcScriptB, 0xFFFF);
    vm.w16(kLastBlockNext, 0);
    vm.w16(kLastBlockState, 0);
    vm.w16(kFree, kNpcFirst);
    for (unsigned n = 0; n < kNpcCount - 1; ++n) {
        const std::uint16_t e = u16(kNpcFirst + n * kNpcSize);
        vm.w16(e + kNext, u16(e + kNpcSize));
        vm.w16(e + kState, 0);
    }
    vm.w16(kControlFree, 0);
    std::uint16_t x = 0;
    for (int k = 0; k < 5; ++k, x = u16(x + kControlStep)) {
        vm.w16(u16(kControlLink + x), u16(x + kControlStep));
        vm.w16(u16(kControlUsed + x), 0);
    }
    vm.w16(u16(kControlLink + x), 0xFFFF);
    vm.w16(u16(kControlUsed + x), 0);
}

void ActorEngine::reset_map(Vm& vm) {
    uploads_.clear();  // do not send CGRAM uploads from the previous map
    // $8FB1DA (map loader $908E95): active chain Dog, Boy; used list empty; blocks 0-28 free and linked in order,
    // block 29 with next link 0 ($4E59) and state 0 ($4E0B); control blocks $59, $B2, $10B, $164, $1BD free (block 0
    // remains assigned to the Dog via +$98).
    vm.w16(kNpcCount2, 2);
    vm.w16(kActiveCount, 2);
    vm.w16(kWaitingCount, 0);
    vm.w16(kChain, kDog);
    vm.w16(kDog + kNext, kBoy);
    vm.w16(kBoy + kNext, 0);
    vm.w16(kWaiting, 0);
    vm.w16(kLastBlockNext, 0);
    vm.w16(kLastBlockState, 0);
    vm.w16(kFree, kNpcFirst);
    for (unsigned n = 0; n < kNpcCount - 1; ++n) {
        const std::uint16_t e = u16(kNpcFirst + n * kNpcSize);
        vm.w16(e + kNext, u16(e + kNpcSize));
        vm.w16(e + kState, 0);
    }
    vm.w16(kControlFree, kControlStep);
    std::uint16_t x = kControlStep;
    for (int k = 0; k < 4; ++k, x = u16(x + kControlStep)) {
        vm.w16(u16(kControlLink + x), u16(x + kControlStep));
        vm.w16(u16(kControlUsed + x), 0);
    }
    vm.w16(u16(kControlLink + x), 0xFFFF);
    vm.w16(u16(kControlUsed + x), 0);
}

void ActorEngine::reset_palettes(Vm& vm) {
    constexpr std::uint16_t kCleared = 0x13D4, kClearedEnd = 0x13F4;
    uploads_.clear();
    vm.w16(script::kColorQueueWrite, 0);
    vm.w16(script::kColorQueueRead, 0);
    for (std::uint16_t row = 0; row < 8; ++row) vm.w16(u16(kPalCache + 2 * row), 0);
    for (std::uint16_t a = kCleared; a < kClearedEnd; a = u16(a + 2)) vm.w16(a, 0);
}

}  // namespace evermore

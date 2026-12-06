#include "scene/actors.h"

// Listen der Figuren-Engine zurücksetzen: neues Spiel ($8FB15D), Kartenlader ($8FB1DA) und Palettenmerker ($90CBF4).
// Getrennt von actors.cpp, damit beide Dateien unter der Längengrenze bleiben.
namespace evermore {

using script::u16;
using script::Vm;
using namespace actors;

namespace {
constexpr std::uint16_t kNext = w(ActorWord::Next), kState = w(ActorWord::State);
}  // namespace

void ActorEngine::clear_effects(Vm& vm) {
    // $90D7EE, $90DC44 (mit den Blitzen), $8FDEBE (Bedeutung der übrigen Listen offen, actors.h).
    bolts_.clear();
    vm.w16(kFxStop, 0);
    for (int x = kFxClearLast; x >= 0; x -= kFxClearStep) vm.w16(u16(kFxClear + x), 0);
    vm.w16(kFxRing, kFxFirst);
    for (std::uint16_t x = kFxFirst; x < kFxEnd; x = u16(x + kFxSize)) vm.w16(u16(x + 0x10), 0);
    vm.w16(kListBTimerA, 1);
    vm.w16(kListBTimerB, 0x0258);
    vm.w16(kListBCountA, 0);
    vm.w16(kListBCountB, 0);
    vm.w16(kListBRingA, kListBFirst);
    vm.w16(kListBRingB, kListBFirst);
    for (int k = 0; k < kListBCount; ++k) vm.w16(u16(kListBFirst + k * kListBSize + 0x0C), 0);
}

void ActorEngine::reset_figures(Vm& vm) {
    // $8FB33F (CHANGE_MAP vor dem Lader): Junge und Hund stehen ($8FB385 mit ihrer Stehanimation $0A58 bzw.
    // $0AA2), jede angelegte Nebenfigur wird frei ($8FB2CF), die Effektlisten leer.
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
         {ActorWord::SpawnArg, ActorWord::Partner, ActorWord::Timer, ActorWord::Timer2, ActorWord::ScriptCall,
          ActorWord::ScriptArg, ActorWord::Talk, ActorWord::Height, ActorWord::Height2, ActorWord::Field76})
        vm.w16(e + w(f), 0);
    vm.w16(e + w(ActorWord::NpcScript), 0xFFFF);
    release_control(vm, e);
    drop_motion(vm, e);
}

void ActorEngine::reset_new(Vm& vm) {
    uploads_.clear();
    // $8FB15D: Effektlisten frei ($90D7EE, $90DC44, $8FDEBE), Zähler 0, Heimat aus der Lage, Zeitgeber $1466 aus dem
    // Zufall ($8FB23E), Zeichenkette leer, alle 30 Blöcke der Reihe nach in der Freiliste (Block 29 zuletzt, +$10 = 0
    // für die Blöcke 0-28), NPC-Skripte leer, Steuerblöcke frei ($3BC7 = 0, $59, $B2, ..., zuletzt $FFFF). Die
    // wartende Liste $3DE1 setzt $8FB15D nicht; das neue Spiel ($8F803C) schreibt sie selbst.
    clear_effects(vm);
    for (const std::uint16_t a : {kNpcCount2, kActiveCount, kWaitingCount, kSpawnField24}) vm.w16(a, 0);
    vm.w16(kSpawnHomeX, 0x8000);
    vm.w16(kSpawnHomeY, 0x8000);
    bool carry = false;  // aus der letzten Addition in $8FDEBE
    const std::uint16_t r = script::random_step(vm.mem, carry);
    vm.w16(kIdleTimer, u16((r & 0x07FF) + 0x04B0 + (carry ? 1 : 0)));
    vm.w16(kChain, 0);
    vm.w16(kNpcScriptCursor, kNpcFirst);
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
    uploads_.clear();  // CGRAM-Aufträge der vorigen Karte gehen nicht mehr hinaus
    // $8FB1DA (Kartenlader $908E95): Zeichenkette Hund, Junge; benutzte Liste leer; Blöcke 0-28 frei und der Reihe
    // nach verkettet, Block 29 mit Verkettung 0 ($4E59) und Zustand 0 ($4E0B); Steuerblöcke $59, $B2, $10B, $164,
    // $1BD frei (Block 0 bleibt dem Hund, +$98).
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
    constexpr std::uint16_t kQueueA = 0x1290, kQueueB = 0x1292, kCleared = 0x13D4, kClearedEnd = 0x13F4;
    uploads_.clear();
    vm.w16(kQueueA, 0);
    vm.w16(kQueueB, 0);
    for (std::uint16_t row = 0; row < 8; ++row) vm.w16(u16(kPalCache + 2 * row), 0);
    for (std::uint16_t a = kCleared; a < kClearedEnd; a = u16(a + 2)) vm.w16(a, 0);
}

}  // namespace evermore

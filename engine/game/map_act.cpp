#include "game/map_act.h"

#include <algorithm>
#include <array>
#include <cstddef>

#include "core/bytes.h"
#include "scene/party.h"
#include "script/memory.h"

namespace evermore::game {
namespace {

// The pairs stand side by side in the landing scripts of the flying machine ($93DF15, $93DF43, $93DF71) and on the way
// to Omnitopia ($9BD2A5). Podunk: $93E89D, the purse of a new game.
constexpr ActState kPodunk{10, 0}, kPrehistoria{2, 0}, kAntiqua{6, 3}, kGothica{8, 6}, kOmnitopia{12, 9};

// Maps of each act, from the start scripts that write $2443 or $2348; a map whose script writes neither belongs to the
// maps it is reached from (CHANGE_MAP). Special cases:
// - 83 and 106, the fall into Antiqua, still have the wolf and talons: only the arrival on 104 changes both ($9686B1).
// - 53 has the caves of Prehistoria and one of Antiqua; its start script puts a jump into the first one.
constexpr std::array kPodunkMaps = {2, 3, 49, 50};
constexpr std::array kPrehistoriaMaps = {1,  22, 23, 24, 37, 38, 39, 51, 52, 53, 54,  56,  59,  60,  61, 62,
                                         63, 65, 80, 81, 82, 83, 89, 90, 91, 92, 101, 102, 103, 105, 106};
constexpr std::array kAntiquaMaps = {4,  5,  6,  7,  8,  9,  10, 11, 12, 27, 28, 29, 30, 35, 36,  40,  41,  42, 43,
                                     44, 45, 46, 47, 48, 58, 75, 76, 77, 79, 85, 86, 87, 88, 100, 104, 107, 109};
constexpr std::array kGothicaMaps = {13,  14,  15,  16,  17,  18,  19,  20,  25,  26,  31,  32,  33,  34,
                                     55,  57,  64,  78,  93,  94,  95,  96,  98,  99,  108, 110, 111, 112,
                                     113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125};
constexpr std::array kOmnitopiaMaps = {0, 66, 67, 68, 69, 70, 71, 72, 73, 74, 84, 126};

constexpr int kCavesMap = 53;
constexpr std::size_t kCaveRoom = 0x234E;  // which cave of map 53 the camera stays in: 1 to 4 Prehistoria, 5 Antiqua

// How the party walks in after a map change (script $93A050, which clears it): an exit script sets it, 4 is up.
constexpr std::size_t kArrivalWalk = 0x238F;
constexpr std::uint16_t kWalkUp = 4;
// Hall of Ivor Tower: its start script puts a jump on the exit to map 110 ($9BC868), and without the walk the party
// leaves again at once.
constexpr int kIvorTowerHallMap = 111;

template <std::size_t N>
bool has(const std::array<int, N>& maps, int map) {
    return std::find(maps.begin(), maps.end(), map) != maps.end();
}

}  // namespace

std::optional<ActState> act_state(int map) {
    if (has(kPodunkMaps, map)) return kPodunk;
    if (has(kPrehistoriaMaps, map)) return kPrehistoria;
    if (has(kAntiquaMaps, map)) return kAntiqua;
    if (has(kGothicaMaps, map)) return kGothica;
    if (has(kOmnitopiaMaps, map)) return kOmnitopia;
    return std::nullopt;
}

void enter_act(evermore::span<std::uint8_t> wram, int map) {
    const auto act = act_state(map);
    if (!act) return;
    request_dog(wram, act->dog);
    wram[script::kCurrency] = act->currency;
    if (map == kCavesMap) wram[kCaveRoom] = 1;
    write_u16(wram, kArrivalWalk, map == kIvorTowerHallMap ? kWalkUp : std::uint16_t{0});
}

}  // namespace evermore::game

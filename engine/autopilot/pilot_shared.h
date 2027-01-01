#pragma once
// What the parts of the pilot (pilot.cpp, pilot_ring.cpp) share.
#include <cstdint>
#include <optional>
#include <vector>

#include "core/bytes.h"
#include "game/field_stage.h"
#include "game/game_data.h"
#include "scene/pad.h"
#include "scene/script_map.h"
#include "script/memory.h"
#include "sprite/actor_word.h"

namespace evermore::autopilot {

// Something has to hold this long before it counts: fades and script pauses pass through short quiet frames.
inline constexpr int kSteadyFrames = 30;
inline constexpr int kMenuRest = 20;
inline constexpr std::uint16_t kIdle = 0;  // nothing pressed
inline constexpr int kReach = 2;           // this close a spot on the map counts as reached
inline constexpr int kShootEvery = 40, kShootFrames = 3;
inline constexpr int kChargeFull = 0x400;         // attack gauge 100 % (ActorWord::Charge)
inline constexpr int kReachX = 32, kReachY = 32;  // this close the blow hits
inline constexpr int kNear = 48;                  // closer and moving: stand still, it walks into the blow

using Buttons = std::optional<std::uint16_t>;

constexpr std::uint16_t bits(Pad p) {
    return static_cast<std::uint16_t>(p);
}

inline const ScriptMap* map_of(const game::Scene& scene) {
    if (scene.kind() != game::SceneKind::Field) return nullptr;
    return static_cast<const game::FieldStage&>(scene).script_map();
}

// The player controls: no event script runs, a figure belongs to them, the picture is bright, no menu is open.
inline bool in_control(const ScriptMap& map) {
    const Bytes mem = map.script().mem;
    return peek_u16(mem, script::kList) == 0 && peek_u16(mem, script::kPlayer) != 0 && !map.in_ring() &&
           mem[script::kBrightness] == script::kFullBrightness;
}

// The figure of the player obeys the pad, also while a script runs beside it (the loop of a boss fight): no script
// holds it (State bits 0 and 5), it is not in the middle of a blow or a fall (bit 6) and no script steers it
// (Attached2).
inline bool obeys(const ScriptMap& map) {
    const Bytes mem = map.script().mem;
    const std::uint16_t player = peek_u16(mem, script::kPlayer);
    if (player == 0 || map.in_ring() || mem[script::kBrightness] != script::kFullBrightness) return false;
    constexpr std::uint16_t kHeld = 0x0061, kNotSteered = 0x8000;
    const auto field = [&](ActorWord w) { return peek_u16(mem, std::size_t{player} + static_cast<std::size_t>(w)); };
    return !(field(ActorWord::State) & kHeld) && (field(ActorWord::Attached2) & kNotSteered);
}

inline std::uint16_t word_of(const ScriptMap& map, std::uint16_t figure, ActorWord field) {
    return peek_u16(map.script().mem, static_cast<std::size_t>(figure) + static_cast<std::size_t>(field));
}

// The attackable enemies of the map. Off screen an enemy sleeps in the waiting list ($3DE1, $8FC4A9) and only
// wakes up when one walks there.
std::vector<std::uint16_t> standing_enemies(const game::GameData& data, const ScriptMap& map);

}  // namespace evermore::autopilot

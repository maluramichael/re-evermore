#pragma once
// What the parts of the pilot (pilot.cpp, pilot_ring.cpp) share.
#include <cstdint>
#include <optional>

#include "game/field_stage.h"
#include "scene/pad.h"
#include "scene/script_map.h"

namespace evermore::autopilot {

// So lange muss etwas gelten, bis es zählt: Blenden und Skriptpausen gehen durch kurze ruhige Bilder.
inline constexpr int kSteadyFrames = 30;
inline constexpr int kMenuRest = 20;
inline constexpr std::uint16_t kIdle = 0;  // nichts gedrückt

using Buttons = std::optional<std::uint16_t>;

constexpr std::uint16_t bits(Pad p) {
    return static_cast<std::uint16_t>(p);
}

inline const ScriptMap* map_of(const game::Scene& scene) {
    if (scene.kind() != game::SceneKind::Field) return nullptr;
    return static_cast<const game::FieldStage&>(scene).script_map();
}

}  // namespace evermore::autopilot

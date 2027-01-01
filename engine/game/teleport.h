#pragma once
// The teleporter of the F10 menu, for testers with cheats on (card EVE-6367): into any map of the ROM, with the
// equipment of the running game, of a new game or with everything. The jump goes through the map change of the
// original ($8CDF5A, ScriptMap::teleport), so the map runs its own start script.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "core/span.h"

#include "game/field_stage.h"
#include "game/game_data.h"

namespace evermore::game {

// What the player has after a jump.
enum class Kit : std::uint8_t { Carried, NewGame, Everything };

struct Spot {
    std::uint16_t x = 0, y = 0;  // map pixels
};

// Where to set the party down on a room: the place the game's own map changes (CHANGE_MAP, op $22) lead to most often,
// as far as it is free ground there; else the middle of the largest free area of the map.
Spot teleport_spot(Bytes rom, const Room& room);

// A new game at the first moment the player controls the boy: title, names "Boy" and the dog's, prologue unseen.
// Plays about 16000 logic frames; nullptr if the replica of the prologue stops earlier.
std::unique_ptr<FieldStage> new_game_stage(const GameData& data);

// The scene that leaves the running map of from for map. NewGame: from has to be a new game. A boy without a weapon
// gets the first one: the story never has him on most maps without one, and their scripts arm him. Dog and currency are
// those of the act of the map (game/map_act.h).
std::unique_ptr<FieldStage> teleport_stage(const GameData& data, const FieldStage& from, const Room& map, Kit kit);

}  // namespace evermore::game

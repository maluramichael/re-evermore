#pragma once
// Jump right in (-start <checkpoint>, development only): first scene from a checkpoint of the slice oracle
// (docs/slice.md, .local/oracle/<nn>-<name>/).
//   - Maps (all but 0 and 97): map scene from the WRAM dump (Field::restore_from_wram), the rest of the picture
//     state from the dump (registers, BG3, figures).
//   - Logo, title and name entry (map 0 and 97): the flow from power on with the oracle's START (frame 2153) is
//     replayed up to the frame of the checkpoint. It does not replay further inputs (the name).
#include <filesystem>
#include <memory>
#include <string>

#include "game/game_data.h"
#include "game/scene.h"

namespace evermore::game {

// Oracle folder: environment variable EVERMORE_ORACLE, otherwise <ROM folder>/../oracle.
std::filesystem::path oracle_root(const std::filesystem::path& rom_file);
// Folder of the checkpoint: exact name ("23-vorspann-podunk-einblenden") or the name without number. Empty if
// there is none.
std::filesystem::path find_checkpoint(const std::filesystem::path& root, const std::string& name);
// "frame" from the checkpoint's state.json (first occurrence, frame number as the scenes count it), -1 if it is
// missing or not a number.
int checkpoint_frame(const std::filesystem::path& dir);
// Builds the first scene; loads the map into data for it. nullptr with an error text if the checkpoint is missing
// or no scene fits it.
std::unique_ptr<Scene> scene_from_checkpoint(GameData& data, const std::filesystem::path& dir, std::string& error);

}  // namespace evermore::game

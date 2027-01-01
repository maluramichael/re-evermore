#pragma once
// What a run begins with: the first scene (power on, -room or -start) and the developer save of -load. -load
// takes a slot (1 to 9, game/dev_slots.h) or a slot file (game/devstate.h) and replays its inputs from this
// start.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "game/devstate.h"
#include "game/game_data.h"
#include "game/scene.h"

namespace evermore::game {

// checkpoint (-start) before room (-room) before power on. name gets the description as the slot files have it
// ("boot", "room 49", "checkpoint 23-..."). nullptr with an error text if the checkpoint is missing.
std::unique_ptr<Scene> first_scene(GameData& data, const std::filesystem::path& rom_file, std::optional<int> room,
                                   const std::string& checkpoint, std::string& name, std::string& error);

struct LoadSource {
    std::filesystem::path file;
    int slot = 0;       // 1 to 9, 0: a file from elsewhere
    std::string start;  // start the state belongs to
};

// what: "1" to "9" means the slot in folder dir, otherwise it is the path of a slot file. Reads the header;
// false with an error text if the file does not exist or is not a slot file.
bool find_load(const std::wstring& what, const std::filesystem::path& dir, LoadSource& out, std::string& error);

// Sets room or checkpoint as the slot began: without -room and -start -load needs neither. The checkpoint comes
// from a file and becomes part of a path, so only a plain folder name is valid (letters, digits, '-' and '_':
// no "..", no drive, no UNC, no separator). false for another, nothing set.
bool adopt_start(const std::string& start, std::optional<int>& room, std::string& checkpoint);

// Inputs of the slot. false with an error text if it belongs to another ROM (SHA1 rom) or another start than
// this run, or is broken.
bool read_load(const LoadSource& source, const std::string& rom, const std::string& start, DevState& state,
               std::string& error);

}  // namespace evermore::game

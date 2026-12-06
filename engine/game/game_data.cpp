#include "game/game_data.h"

#include <utility>

namespace evermore::game {

GameData::GameData(std::vector<std::uint8_t> rom, const Sram& sram)
    : rom_(std::move(rom)),
      sram_(sram),
      boot_(extract_boot(rom_)),
      name_entry_(extract_name_entry(rom_)),
      load_menu_(extract_load_menu(rom_)),
      hud_(read_hud_assets(rom_)) {
    load_room(kPrologueMap);
}

bool GameData::any_save() const {
    for (int k = 0; k < kSaveSlots; ++k)
        if (sram_.slot_valid(k)) return true;
    return false;
}

void GameData::load_room(int map) {
    if (!rooms_.count(map)) rooms_[map] = std::make_unique<Room>(read_room(rom_, map));
}

const Room* GameData::room(int map) const {
    const auto it = rooms_.find(map);
    return it == rooms_.end() ? nullptr : it->second.get();
}

}  // namespace evermore::game

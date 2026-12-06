#include "game/game_data.h"

#include <utility>

#include "scene/intro.h"

namespace evermore::game {

GameData::GameData(std::vector<std::uint8_t> rom, const Sram& sram)
    : rom_(std::move(rom)),
      sram_(sram),
      boot_(extract_boot(rom_)),
      name_entry_(extract_name_entry(rom_)),
      load_menu_(extract_load_menu(rom_)),
      load_confirm_(extract_load_confirm(rom_)),
      hud_(read_hud_assets(rom_)) {
    load_room(kPrologueMap);
    for (const int map : IntroScene::kMaps) load_room(map);
    // Karten der gültigen Spielstände, für "Yes" in der Ladefrage.
    for (int k = 0; k < kSaveSlots; ++k)
        if (sram_.slot_valid(k)) {
            const SlotSummary s = slot_summary(sram_, k);
            if (s.valid) load_room(s.map);
        }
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

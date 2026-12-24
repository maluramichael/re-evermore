#include "game/game_data.h"

#include <exception>
#include <string>
#include <utility>

#include "core/log.h"
#include "scene/intro.h"

namespace evermore {
namespace game {
namespace {

// $808B87: ist kein Platz gültig, setzt der Start die Tonart ($306000) auf 1 (Stereo).
Sram at_start(Sram ram) {
    bool any = false;
    for (int k = 0; k < kSaveSlots; ++k) any = any || ram.slot_valid(k);
    if (!any) ram.set_sound_option(1);
    return ram;
}

}  // namespace

GameData::GameData(std::vector<std::uint8_t> rom, const Sram& sram)
    : rom_(std::move(rom)),
      sram_(at_start(sram)),
      card_(sram_),
      boot_(extract_boot(rom_)),
      name_entry_(extract_name_entry(rom_)),
      load_menu_(extract_load_menu(rom_)),
      load_confirm_(extract_load_confirm(rom_)),
      hud_(read_hud_assets(rom_)),
      ring_(rom_),
      flight_(read_flight_data(rom_)) {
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
    std::unique_ptr<Room>& slot = rooms_[map];
    if (!slot) slot = std::make_unique<Room>(read_room(rom_, map));
}

const Room* GameData::room(int map) const {
    auto it = rooms_.find(map);
    if (it == rooms_.end()) {
        std::unique_ptr<Room> read;
        try {  // Extraktionsgrenze: die Ausnahme endet hier, nicht im Spieltakt
            read = std::make_unique<Room>(read_room(rom_, map));
        } catch (const std::exception& e) {
            log_line("Karte " + std::to_string(map) + " nicht lesbar: " + e.what());
        }
        it = rooms_.emplace(map, std::move(read)).first;
    }
    return it->second.get();
}

}  // namespace game
}  // namespace evermore

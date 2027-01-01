#pragma once
// All data the scenes of the flow need, read from the ROM once. The scenes hold references to it (also their
// copies in snapshots), so GameData can be neither copied nor moved and outlives every flow that uses it.
#include <cstdint>
#include <map>
#include <memory>
#include <vector>

#include "menu/ring_rom.h"
#include "save/sram.h"
#include "scene/boot.h"
#include "scene/field_snes.h"
#include "scene/flight.h"
#include "scene/load_confirm.h"
#include "scene/load_menu.h"
#include "scene/name_entry.h"
#include "world/room.h"

namespace evermore::game {

// First map of the intro (Podunk), destination of the flow after the name entry; GameData always loads it.
constexpr int kPrologueMap = 49;

class GameData {
public:
    // Replayed writes belong to the candidate run. The real battery save stays available after cancellation.
    class ReplayCard {
    public:
        ReplayCard(const GameData& data, Sram& card) : data_(data), previous_(data.replay_card_) {
            data_.replay_card_ = &card;
        }
        ~ReplayCard() { data_.replay_card_ = previous_; }
        ReplayCard(const ReplayCard&) = delete;
        ReplayCard& operator=(const ReplayCard&) = delete;
        ReplayCard(ReplayCard&&) = delete;
        ReplayCard& operator=(ReplayCard&&) = delete;

    private:
        const GameData& data_;
        Sram* previous_;
    };

    // rom: headerless Europe ROM. Throws at the extraction boundary for broken data.
    GameData(std::vector<std::uint8_t> rom, const Sram& sram);
    GameData(const GameData&) = delete;
    GameData& operator=(const GameData&) = delete;

    const std::vector<std::uint8_t>& rom() const { return rom_; }
    const BootData& boot() const { return boot_; }
    const NameEntryData& name_entry() const { return name_entry_; }
    const LoadMenuData& load_menu() const { return load_menu_; }
    const LoadConfirmData& load_confirm() const { return load_confirm_; }
    const HudAssets& hud() const { return hud_; }
    const menu::RingRom& ring_tables() const { return ring_; }
    const FlightData& flight() const { return flight_; }
    const Sram& sram() const { return sram_; }
    // What the save menu sees and writes; at the start like sram(). Title and load menu keep reading sram(): so the
    // replay from power on stays the same even after saving.
    const Sram& card() const { return replay_card_ ? *replay_card_ : card_; }
    void keep_save(const Sram& ram) const {
        if (replay_card_) {
            *replay_card_ = ram;
            return;
        }
        card_ = ram;
        ++saves_;
    }
    int saves() const { return saves_; }
    // At least one valid save: START on the title then leads to the load menu instead of the name entry.
    bool any_save() const;

    // Read the map (before the game tick: read_room throws for broken data). Can be called repeatedly.
    void load_room(int map);
    // The map, read the first time (also on a map change of a script, hence without exception); nullptr if it does
    // not exist or its data is broken.
    const Room* room(int map) const;

private:
    std::vector<std::uint8_t> rom_;
    Sram sram_;
    mutable Sram card_;
    mutable Sram* replay_card_ = nullptr;
    mutable int saves_ = 0;
    BootData boot_;
    NameEntryData name_entry_;
    LoadMenuData load_menu_;
    LoadConfirmData load_confirm_;
    HudAssets hud_;
    menu::RingRom ring_;
    FlightData flight_;
    mutable std::map<int, std::unique_ptr<Room>> rooms_;  // cache, empty entry: not readable
};

}  // namespace evermore::game

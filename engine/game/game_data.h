#pragma once
// Alle Daten, die die Szenen des Ablaufs brauchen, einmal aus der ROM gelesen. Die Szenen halten Referenzen darauf
// (auch ihre Kopien in Schnappschüssen), deshalb ist GameData weder kopier- noch verschiebbar und lebt länger als
// jeder Ablauf, der sie benutzt.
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

// Erste Karte des Vorspanns (Podunk), Ziel des Ablaufs nach der Namenseingabe; GameData lädt sie immer.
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

    // rom: kopflose Europa-ROM. Wirft an der Extraktionsgrenze bei kaputten Daten.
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
    // Was das Speichermenü sieht und schreibt; am Anfang wie sram(). Titel und Lademenü lesen weiter sram(): so bleibt
    // das Nachspielen vom Einschalten an auch nach dem Speichern gleich.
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
    // Mindestens ein gültiger Spielstand: START im Titel führt dann ins Lademenü statt in die Namenseingabe.
    bool any_save() const;

    // Karte lesen (vor dem Spieltakt: read_room wirft bei kaputten Daten). Mehrfach aufrufbar.
    void load_room(int map);
    // Die Karte, beim ersten Mal gelesen (auch beim Kartenwechsel eines Skripts, deshalb ohne Ausnahme); nullptr, wenn
    // es sie nicht gibt oder ihre Daten kaputt sind.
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
    mutable std::map<int, std::unique_ptr<Room>> rooms_;  // Zwischenspeicher, leerer Eintrag: nicht lesbar
};

}  // namespace evermore::game

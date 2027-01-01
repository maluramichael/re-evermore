#pragma once
// Womit ein Lauf beginnt: die erste Szene (Einschalten, -room oder -start) und der Entwickler-Spielstand von -load.
// -load nimmt einen Platz (1 bis 9, game/dev_slots.h) oder eine Platzdatei (game/devstate.h) und spielt dessen
// Eingaben ab diesem Start nach.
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

// checkpoint (-start) vor room (-room) vor Einschalten. name bekommt die Beschreibung, wie sie in den Platzdateien
// steht ("boot", "room 49", "checkpoint 23-..."). nullptr mit Fehlertext, wenn der Prüfpunkt fehlt.
std::unique_ptr<Scene> first_scene(GameData& data, const std::filesystem::path& rom_file, std::optional<int> room,
                                   const std::string& checkpoint, std::string& name, std::string& error);

struct LoadSource {
    std::filesystem::path file;
    int slot = 0;       // 1 bis 9, 0: eine Datei von anderswo
    std::string start;  // Start, zu dem der Stand gehört
};

// what: "1" bis "9" meint den Platz im Ordner dir, sonst ist es der Pfad einer Platzdatei. Liest den Kopf; false mit
// Fehlertext, wenn es die Datei nicht gibt oder sie keine Platzdatei ist.
bool find_load(const std::wstring& what, const std::filesystem::path& dir, LoadSource& out, std::string& error);

// Setzt room oder checkpoint so, wie der Platz begann: ohne -room und -start braucht -load keinen von beiden. Der
// Prüfpunkt kommt aus einer Datei und wird Teil eines Pfads, darum gilt nur ein einfacher Ordnername (Buchstaben,
// Ziffern, '-' und '_': kein "..", kein Laufwerk, kein UNC, kein Trenner). false bei einem anderen, nichts gesetzt.
bool adopt_start(const std::string& start, std::optional<int>& room, std::string& checkpoint);

// Eingaben des Platzes. false mit Fehlertext, wenn er zu einer anderen ROM (SHA1 rom) oder einem anderen Start als
// diesem Lauf gehört oder kaputt ist.
bool read_load(const LoadSource& source, const std::string& rom, const std::string& start, DevState& state,
               std::string& error);

}  // namespace evermore::game

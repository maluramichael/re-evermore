#pragma once
// Direkt einsteigen (-start <prüfpunkt>, nur für die Entwicklung): erste Szene aus einem Prüfpunkt des Slice-Orakels
// (docs/slice.md, .local/oracle/<nn>-<name>/).
//   - Karten (alles außer 0 und 97): Kartenszene aus dem WRAM-Abzug (Field::restore_from_wram), der übrige
//     Bildzustand aus dem Abzug (Register, BG3, Figuren).
//   - Logo, Titel und Namenseingabe (Karte 0 und 97): der Ablauf ab dem Einschalten mit dem START des Orakels
//     (Bild 2153) bis zum Bild des Prüfpunkts nachgespielt. Weitere Eingaben (der Name) spielt er nicht nach.
#include <filesystem>
#include <memory>
#include <string>

#include "game/game_data.h"
#include "game/scene.h"

namespace evermore::game {

// Orakel-Ordner: Umgebungsvariable EVERMORE_ORACLE, sonst <ROM-Ordner>/../oracle.
std::filesystem::path oracle_root(const std::filesystem::path& rom_file);
// Ordner des Prüfpunkts: genauer Name ("23-vorspann-podunk-einblenden") oder der Name ohne Nummer. Leer, wenn es
// keinen gibt.
std::filesystem::path find_checkpoint(const std::filesystem::path& root, const std::string& name);
// "frame" aus state.json des Prüfpunkts (erstes Vorkommen, Bildnummer wie die Szenen sie zählen), -1 wenn es fehlt
// oder keine Zahl ist.
int checkpoint_frame(const std::filesystem::path& dir);
// Baut die erste Szene; lädt dafür die Karte in data. nullptr mit Fehlertext, wenn der Prüfpunkt fehlt oder keine
// Szene dazu passt.
std::unique_ptr<Scene> scene_from_checkpoint(GameData& data, const std::filesystem::path& dir, std::string& error);

}  // namespace evermore::game

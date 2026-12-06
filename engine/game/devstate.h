#pragma once
// Plätze der Entwicklertasten als Datei, damit sie einen Neustart des Programms überleben. Statt jede Szene zu
// serialisieren, steht darin, womit der Ablauf begann, und alle Eingaben seit dem Start (als Lauflängen); geladen
// wird durch Nachspielen (Flow::replay). Das geht, solange die Szenen deterministisch sind; ändert sich der Code
// einer Szene, landet ein alter Platz an einer anderen Stelle.
//
// Format (Text):
//   re-evermore devstate 1
//   start <Beschreibung des Starts, z. B. boot oder checkpoint 23-vorspann-podunk-einblenden>
//   inputs <Zahl der Logikbilder>
//   <anzahl> <pad-bits hex>      je Lauf gleicher Eingaben
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace evermore::game {

// Ordner der Plätze: im Arbeitsbaum des Repos .local/devstates (erster Vorfahr des Exe-Ordners mit .local und .git),
// sonst %LOCALAPPDATA%\re-evermore\devstates.
std::filesystem::path devstate_dir(const std::filesystem::path& exe_dir);
std::filesystem::path devstate_file(const std::filesystem::path& dir, int slot);

bool save_devstate(const std::filesystem::path& file, const std::string& start,
                   const std::vector<std::uint16_t>& inputs);
// false, wenn die Datei fehlt oder nicht passt.
bool load_devstate(const std::filesystem::path& file, std::string& start, std::vector<std::uint16_t>& inputs);

}  // namespace evermore::game

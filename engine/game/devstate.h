#pragma once
// Plätze der Entwicklertasten als Datei, damit sie einen Neustart des Programms überleben. Statt jede Szene zu
// serialisieren, steht darin, womit der Ablauf begann, und alle Eingaben seit dem Start (als Lauflängen); geladen
// wird durch Nachspielen (Flow, verteilt über mehrere Durchläufe der Hauptschleife, game/dev_slots.h). Das geht,
// solange die Szenen deterministisch sind; ändert sich der Code einer Szene, landet ein alter Platz an einer anderen
// Stelle. Neben der Datei liegt ein Vorschaubild in halber Größe (slot<n>.bmp).
//
// Format (Text), Version 2 (Version 1 hat nur start und inputs und bleibt lesbar):
//   re-evermore devstate 2
//   start <Beschreibung des Starts, z. B. boot oder checkpoint 23-vorspann-podunk-einblenden>
//   scene <Name der Szene beim Speichern, darf Leerzeichen enthalten>
//   map <Karte oder -1>
//   frame <Bild F wie im Orakel>
//   hz <Logik-Takt beim Speichern>
//   saved <Ortszeit beim Speichern, JJJJ-MM-TT hh:mm:ss>
//   inputs <Zahl der Logikbilder>
//   <anzahl> <pad-bits hex>      je Lauf gleicher Eingaben
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace evermore::game {

constexpr int kDevStateVersion = 2;
// Höchstens so viele Logikbilder hat ein Platz (gut elf Stunden Spiel mit 50 Hz): Obergrenze beim Lesen gegen
// kaputte Zahlen und zugleich beim Nachspielen.
constexpr std::size_t kMaxDevStateInputs = 2'000'000;

// Was das Menü der Plätze zeigt, ohne die Eingaben zu lesen. Unbekannt (Version 1): leer bzw. -1 bzw. 0.
struct DevStateMeta {
    std::string scene;
    int map = -1;
    int frame = -1;
    int logic_hz = 0;
    std::string saved;
};

struct DevState {
    int version = kDevStateVersion;
    std::string start;
    DevStateMeta meta;
    std::size_t ticks = 0;              // Zahl der Logikbilder laut Kopf
    std::vector<std::uint16_t> inputs;  // leer nach load_devstate_header
};

// Ordner der Plätze: im Arbeitsbaum des Repos .local/devstates (erster Vorfahr des Exe-Ordners mit .local und .git),
// sonst %LOCALAPPDATA%\re-evermore\devstates.
std::filesystem::path devstate_dir(const std::filesystem::path& exe_dir);
std::filesystem::path devstate_file(const std::filesystem::path& dir, int slot);
std::filesystem::path devstate_preview_file(const std::filesystem::path& dir, int slot);

// Schreibt immer Version 2 mit s.inputs (s.ticks und s.version zählen nicht).
bool save_devstate(const std::filesystem::path& file, const DevState& s);
// false, wenn die Datei fehlt oder nicht passt; out bleibt dann unverändert.
bool load_devstate(const std::filesystem::path& file, DevState& out);
// Nur der Kopf (für das Menü beim Programmstart): inputs bleibt leer, ticks aus der Zeile inputs.
bool load_devstate_header(const std::filesystem::path& file, DevState& out);
// Löscht Platzdatei und Vorschaubild; false, wenn eins davon da war und nicht gelöscht werden konnte.
bool remove_devstate(const std::filesystem::path& dir, int slot);

}  // namespace evermore::game

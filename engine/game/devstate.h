#pragma once
// Plätze der Entwicklertasten als Datei, damit sie einen Neustart des Programms überleben. Statt jede Szene zu
// serialisieren, steht darin, womit der Ablauf begann, mit welcher ROM, und alle Eingaben seit dem Start (als
// Lauflängen); geladen wird durch Nachspielen (Flow, verteilt über mehrere Durchläufe der Hauptschleife,
// game/dev_slots.h). Das geht, solange die Szenen deterministisch sind; ändert sich der Code einer Szene, landet ein
// alter Platz an einer anderen Stelle. Neben der Datei liegt ein Vorschaubild in halber Größe (slot<n>.bmp).
//
// Format (Text), Version 3:
//   re-evermore devstate 3
//   start <Beschreibung des Starts, z. B. boot oder checkpoint 23-vorspann-podunk-einblenden>
//   rom <SHA1 der kopflosen ROM, mit der gespielt wurde>
//   scene <Name der Szene beim Speichern, darf Leerzeichen enthalten>
//   map <Karte oder -1>
//   frame <Bild F wie im Orakel>
//   hz <Logik-Takt beim Speichern>
//   saved <Ortszeit beim Speichern, JJJJ-MM-TT hh:mm:ss>
//   inputs <Zahl der Logikbilder>
//   <anzahl> <pad-bits hex>      je Lauf gleicher Eingaben
// Version 2 hat keine Zeile rom, Version 1 nur start und inputs; beide bleiben lesbar. Ohne rom gilt die Europa-ROM
// (kEuropeRomSha1): bis Version 3 nahm die Engine nur diese an (rom/rom_check.h), also stammen alle älteren Plätze von
// ihr.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace evermore::game {

constexpr int kDevStateVersion = 3;
// Höchstens so viele Logikbilder hat ein Platz (gut elf Stunden Spiel mit 50 Hz): Obergrenze beim Schreiben, beim
// Lesen gegen kaputte Zahlen und beim Nachspielen.
constexpr std::size_t kMaxDevStateInputs = 2'000'000;

// The map can be absent in an old header. A recorded value of -1 means the scene had no map.
struct DevStateMeta {
    std::string scene;
    std::optional<int> map;
    int frame = -1;
    int logic_hz = 0;
    std::string saved;
};

struct DevState {
    int version = kDevStateVersion;
    std::string start;
    std::string rom;  // SHA1 der ROM; bei Version 1 und 2 kEuropeRomSha1
    DevStateMeta meta;
    std::size_t ticks = 0;              // Zahl der Logikbilder laut Kopf
    std::vector<std::uint16_t> inputs;  // leer nach load_devstate_header
};

// Ordner der Plätze: im Arbeitsbaum des Repos .local/devstates (erster Vorfahr des Exe-Ordners mit .local und .git),
// sonst player_slot_dir mit dem Benutzerordner (%LOCALAPPDATA%\re-evermore\devstates).
std::filesystem::path devstate_dir(const std::filesystem::path& exe_dir);
// A player's slots lie in slots beside the program, so a copied folder is a whole installation. Slots of an earlier
// version stay in user_dir, and so do new ones when the program folder takes no files.
std::filesystem::path player_slot_dir(const std::filesystem::path& exe_dir, const std::filesystem::path& user_dir);
std::filesystem::path devstate_file(const std::filesystem::path& dir, int slot);
std::filesystem::path devstate_preview_file(const std::filesystem::path& dir, int slot);

// Schreibt immer Version 3 mit s.inputs (s.ticks und s.version zählen nicht). false bei Schreibfehler oder mehr als
// kMaxDevStateInputs Eingaben (dann bleibt eine vorhandene Datei unverändert).
bool save_devstate(const std::filesystem::path& file, const DevState& s);

// Liest eine Platzdatei in Portionen: open liest die Bytes (bei 2 Mio Läufen 9 MB, wenige Millisekunden) und den Kopf,
// advance zerlegt die Läufe, bis stop() true meldet. Zerlegen am Stück dauert für 2 Mio Läufe gut 50 ms
// (tests/test_game.cpp, game_devstate_limit_and_load_time); im Spieltakt läuft es darum mit Zeitbudget (game/game.h).
class DevStateReader {
public:
    enum class Status : std::uint8_t { Reading, Done, Broken };

    DevStateReader() = default;
    DevStateReader(const DevStateReader&) = delete;  // rest_ zeigt in bytes_
    DevStateReader& operator=(const DevStateReader&) = delete;

    // false, wenn die Datei fehlt, zu groß ist oder der Kopf nicht passt.
    bool open(const std::filesystem::path& file);
    // Kopf (start, rom, Metadaten, ticks); inputs wächst mit advance.
    const DevState& state() const { return state_; }
    // Zerlegt Läufe, bis alle gelesen sind oder stop() true meldet (gefragt nach jeder Zeile, also mindestens eine
    // Zeile je Aufruf); stop leer: bis zum Ende.
    Status advance(const std::function<bool()>& stop);
    // Anteil der gelesenen Läufe in Prozent (nach Bytes).
    int percent() const;
    DevState take() { return std::move(state_); }

private:
    std::string bytes_;
    std::string_view rest_;
    std::size_t body_ = 0;   // Bytes der Läufe
    std::size_t lines_ = 0;  // gelesene Lauf-Zeilen
    DevState state_;
    Status status_ = Status::Broken;
};

// false, wenn die Datei fehlt oder nicht passt; out bleibt dann unverändert (DevStateReader am Stück).
bool load_devstate(const std::filesystem::path& file, DevState& out);
// Nur der Kopf (für das Menü beim Programmstart, liest höchstens 4 KiB): inputs bleibt leer, ticks aus der Zeile
// inputs.
bool load_devstate_header(const std::filesystem::path& file, DevState& out);
// Löscht Platzdatei und Vorschaubild; false, wenn eins davon da war und nicht gelöscht werden konnte.
bool remove_devstate(const std::filesystem::path& dir, int slot);

}  // namespace evermore::game

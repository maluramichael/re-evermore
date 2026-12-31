#pragma once
// Autopilot (HANDBUCH.md Abschnitt 30): spielt die Route in einem Lauf vom Einschalten an, kopflos, ohne Echtzeit und
// ohne Tongerät. Ins Spiel gehen nur Controller-Tasten auf demselben Weg wie die Tastatur (Game::update mit der
// Vorgabebelegung); kein Spielstand, kein Sprung, kein gesetzter Zustand. Die einzige Hilfe ist der Schalter god_mode
// (Junge und Hund sterben nicht), jeder Eingriff wird gezählt.
//
// Rot wird der Lauf, wenn ein Ziel in seiner Zeitgrenze nicht erreicht ist, eine Skript-VM anhält oder die Engine
// einen Zweig ohne Nachbau meldet (auch den Tontreiber: der Tonchip rechnet stumm mit).
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include "core/span.h"

#include "game/game.h"
#include "game/game_data.h"
#include "gfx/image.h"

namespace evermore::autopilot {

struct Result;

struct Options {
    std::filesystem::path route;  // Ordner mit NN_name.route (route.h)
    bool god_mode = false;
    int logic_hz = 60;
    int last_section = 0;  // nur die ersten so vielen Abschnitte spielen, 0 = alle
    // Gezielt prüfen: bis vor den Abschnitt shift_section (1-basiert, 0 = aus) einmal spielen, den Stand im Speicher
    // merken und von dort mit shift_first..shift_last zusätzlichen Leerbildern je einmal weiterspielen. Je Verschiebung
    // eine Zeile im log; failure nennt die roten.
    int shift_section = 0, shift_first = 0, shift_last = 0;
    // Bild an einer Wegmarke ("03-behaelter"), leer: keine Bilder.
    std::function<void(const std::string& name, const Image& picture)> picture;
    // Fortschritt je Abschnitt und am Ende, leer: nichts.
    std::function<void(const std::string& line)> log;
    // Zum Zuschauen (showcase.h); play rechnet ohne sie so schnell wie möglich und ohne Fenster.
    bool sound_device = false;  // Ton hörbar; sonst rechnet der Tonchip stumm mit
    bool music = true;          // false: effects only, no song (-showcase-nomusic)
    // Nach jedem Logikbild, mit dem Slice-Schritt der laufenden Wegmarke; false: abbrechen.
    std::function<bool(const game::Game& game, int step)> shown;
    std::function<void(const game::Game& game, const Result& result)> finished;
    // Der Ton jedes Logikbilds (L, R abwechselnd, game::output_rate), für die Aufnahme (record.h).
    std::function<void(evermore::span<const std::int16_t> lr)> audio;
};

struct Result {
    std::string failure;             // warum der Weg nicht zu Ende ist, leer: angekommen
    std::string state;               // dazu: Szene, Figuren, Skripte, Inventar an der Stelle
    std::vector<std::string> gaps;   // Meldungen "ohne Nachbau", je einmal, mit dem Bild des ersten Auftretens
    std::vector<std::string> known;  // ebenso, in der Route als bekannt eingetragen (gap)
    std::vector<std::string> stale;  // als bekannt eingetragen, aber nicht mehr gemeldet
    int spared = 0;                  // so oft hat god_mode den Tod verhindert
    std::vector<std::pair<std::string, int>> helped;  // the same per section, only those with help
    long long frames = 0;                             // gespielte Logikbilder
    double seconds = 0;                               // echte Dauer
    bool stopped = false;                             // von außen beendet (Fenster zu, Esc, -quit)
    bool arrived() const { return failure.empty() && !stopped; }
    bool clean() const { return arrived() && gaps.empty() && stale.empty(); }
};

// Die Route neben dem Programm: <ordner>/playthrough, sonst tests/playthrough des Repos, wenn ordner dessen
// .local/bin ist. Leer, wenn keine von beiden da ist.
std::filesystem::path default_route(const std::filesystem::path& exe_folder);

// data muss mit leerem Spielstand geladen sein: die Route beginnt ein neues Spiel.
Result play(const game::GameData& data, const Options& options);

}  // namespace evermore::autopilot

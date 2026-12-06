#pragma once
// Einstellungen der Reiter, wie sie in launcher.ini stehen und an evermore.exe gehen. Jede Einstellung der Engine hat
// im Launcher einen Haken oder ein Feld (06.12.2026): Wo ein Schalter dazukommt, kommt er hierher, in die
// Tabelle kPages (launcher.cpp) und in den Test launcher_switches_accepted (tests/test_app.cpp).
#include <string>

namespace evermore::launcher {

// Kartenwahl: Eintrag 0 heißt "ab dem Einschalten" (kein -room), Eintrag k + 1 ist Karte k.
constexpr int kNoRoom = -1;

struct Settings {
    bool skip_intro = true;  // -skipintro
    int hz = 0;              // -hz: 0 = 60, 1 = 50 (wie die Europa-ROM)
    int mode = 0;            // -mode: 0 = zuletzt benutzt (kein Schalter), 1 window, 2 borderless, 3 exclusive
    int borders = 0;         // -borders: 0 blur, 1 black
    bool integer = true;     // -integer
    int renderer = 0;        // -renderer: 0 d3d11, 1 warp
    // Reiter Developer.
    int room = kNoRoom;      // -room
    std::wstring start;      // -start: Prüfpunkt des Orakels, leer = keiner
    int goto_frame = -1;     // -goto, -1 = keins
    std::wstring keys_file;  // -keys @<datei>, leer = keine
    int speed = 0;           // -speed: Index in debug::kSpeeds
    int load = 0;            // -load: Platz 1 bis 9, 0 = keiner
};

// Kommandozeile für evermore.exe: jede Einstellung als eigener Schalter (die Engine kennt ihre Vorgaben nur ohne
// Launcher). Beginnt mit einem Leerzeichen.
std::wstring engine_args(const Settings& st);

// Vorgaben, überschrieben von [launcher] in der ini; Werte außerhalb ihres Bereichs zählen als Vorgabe.
Settings read_settings(const std::wstring& ini);
void save_settings(const std::wstring& ini, const std::wstring& rom, const Settings& st);

}  // namespace evermore::launcher

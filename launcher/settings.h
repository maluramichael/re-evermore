#pragma once
// Einstellungen der Reiter, wie sie in launcher.ini stehen und an evermore.exe gehen. Jeder Startschalter der Engine
// hat im Launcher einen Haken oder ein Feld (HANDBUCH.md Abschnitt 11): Wo ein Schalter dazukommt,
// kommt er in Settings, in die Tabelle kSwitchControls und in kPages (launcher.cpp). Das hält tests/test_launcher.cpp:
// ein Schalter aus app/options.cpp ohne Eintrag macht den Lauf rot.
#include <string>

#include "launcher_resource.h"

namespace evermore::launcher {

// Kartenwahl: Eintrag 0 heißt "ab dem Einschalten" (kein -room), Eintrag k + 1 ist Karte k.
constexpr int kNoRoom = -1;

struct Settings {
    bool skip_intro = true;          // -skipintro
    int hz = 0;                      // -hz: 0 = 60, 1 = 50 (wie die Europa-ROM)
    int language = 0;                // -lang: Index in kLanguageNames, in launcher.ini als Name (wie im Menü)
    int mode = 0;                    // -mode: 0 = zuletzt benutzt (kein Schalter), 1 window, 2 borderless, 3 exclusive
    int borders = 0;                 // -borders: 0 blur, 1 black
    bool integer = true;             // -integer
    std::wstring menu_key = L"F10";  // -menukey: Taste des internen Menüs
    bool wide = true;                // -wide: mehr Karte links und rechts (Breitbild)
    int hud = 0;                     // -hud: 0 an den Rändern, 1 in der Mitte
    int ui_scale = 1;                // -uiscale: Maßstab des HUD am Rand, 1 bis 4
    int renderer = 0;                // -renderer: 0 auto (Direct3D 9, sonst GDI), 1 gdi
    // Reiter Developer.
    int room = kNoRoom;      // -room
    std::wstring start;      // -start: Prüfpunkt des Orakels, leer = keiner
    int goto_frame = -1;     // -goto, -1 = keins
    std::wstring keys_file;  // -keys @<datei>, leer = keine
    int speed = 0;           // -speed: Index in debug::kSpeeds
    int load = 0;            // -load: Platz 1 bis 9, 0 = keiner
    std::wstring sram;       // -sram: Spielstände (.srm), leer = keine
    // Ab hier nur für diesen Start, nicht in launcher.ini: eine gemerkte Aufnahme oder -quit ließe jeden späteren
    // Start im Hintergrund laufen oder sich sofort beenden.
    std::wstring shot;             // -shot <datei.bmp>, leer = keine Aufnahme
    int shot_at = -1;              // -shot-at, -1 = keins
    std::wstring shots;            // -shots <bild,bild,...>
    std::wstring quit;             // -quit <s>, leer = nicht
    bool background = false;       // -background
    bool god_mode = false;         // -godmode: auch nur für diesen Start, sonst spielte man später unbemerkt damit
    bool showcase = false;         // -showcase; Fenster, Tempo und Ton gehen nur mit ihm an die Engine
    bool showcase_sound = false;   // -showcase-sound
    bool showcase_hold = false;    // -showcase-hold
    std::wstring autopilot;        // -autopilot: Ordner der Route, leer = nicht
    std::wstring showcase_window;  // -showcase-window <x>,<y>,<b>,<h>
    std::wstring showcase_speed;   // -showcase-speed
    std::wstring showcase_record;  // -showcase-record <datei.mp4>
};

// Schalter, Bedienelement (launcher_resource.h) und Schlüssel in launcher.ini (nullptr: gilt nur für einen Start).
struct SwitchControl {
    const wchar_t* name;
    int control;
    const wchar_t* ini_key;
};
inline constexpr SwitchControl kSwitchControls[] = {
    {L"-rom", IDC_ROM, L"rom"},
    {L"-skipintro", IDC_SKIP, L"skip_intro"},
    {L"-hz", IDC_HZ, L"hz"},
    {L"-lang", kLanguageControl, L"language"},
    {L"-mode", IDC_MODE, L"mode"},
    {L"-borders", IDC_BORDERS, L"borders"},
    {L"-integer", IDC_INTEGER, L"integer"},
    {L"-menukey", kMenuKeyControl, L"menu_key"},
    {L"-wide", kWideControl, L"widescreen"},
    {L"-hud", kHudControl, L"hud"},
    {L"-uiscale", kUiScaleControl, L"ui_scale"},
    {L"-renderer", IDC_RENDERER, L"renderer"},
    {L"-room", IDC_ROOM, L"room"},
    {L"-start", IDC_START, L"start"},
    {L"-goto", IDC_GOTO, L"goto"},
    {L"-keys", IDC_KEYFILE, L"keys_file"},
    {L"-speed", IDC_SPEED, L"speed"},
    {L"-load", IDC_LOAD, L"load"},
    {L"-sram", IDC_SRAM, L"sram"},
    {L"-godmode", IDC_GODMODE, nullptr},
    {L"-shot", IDC_SHOT, nullptr},
    {L"-shot-at", IDC_SHOT_AT, nullptr},
    {L"-shots", IDC_SHOTS, nullptr},
    {L"-quit", IDC_QUIT, nullptr},
    {L"-background", IDC_BACKGROUND, nullptr},
    {L"-autopilot", IDC_AUTOPILOT, nullptr},
    {L"-showcase", IDC_SHOWCASE, nullptr},
    {L"-showcase-window", IDC_SHOWCASE_WINDOW, nullptr},
    {L"-showcase-speed", IDC_SHOWCASE_SPEED, nullptr},
    {L"-showcase-sound", IDC_SHOWCASE_SOUND, nullptr},
    {L"-showcase-hold", IDC_SHOWCASE_HOLD, nullptr},
    {L"-showcase-record", kRecordControl, nullptr},
};

// Kommandozeile für evermore.exe: -rom und jede Einstellung als eigener Schalter (die Engine kennt ihre Vorgaben nur
// ohne Launcher), Werte maskiert (quote_argument). Beginnt mit einem Leerzeichen.
std::wstring engine_args(const std::wstring& rom, const Settings& st);

// Vorgaben, überschrieben von [launcher] in der ini; Werte außerhalb ihres Bereichs zählen als Vorgabe.
Settings read_settings(const std::wstring& ini);
void save_settings(const std::wstring& ini, const std::wstring& rom, const Settings& st);

}  // namespace evermore::launcher

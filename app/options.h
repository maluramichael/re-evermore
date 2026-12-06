#pragma once
// Kommandozeile der Engine. Reine Funktion, damit der Test sie ohne Prozess prüfen kann.
#include <optional>
#include <string>
#include <vector>

#include "platform/display.h"
#include "world/room.h"

namespace evermore {

struct Options {
    bool background = false;  // -background: Hintergrundmodus, setzt EVERMORE_BACKGROUND für Kindprozesse
    double quit_after = -1;   // -quit <s>: nach s Sekunden beenden (unbeaufsichtigte Läufe), setzt -background
    std::wstring rom;         // -rom <datei>: ROM prüfen; mit -check nur prüfen und beenden
    bool check_only = false;  // -check
    bool version = false;     // -version
    std::optional<int> room;  // -room <id>: Kartenansicht dieser Karte (0 bis 126) statt Einschalten
    std::wstring shot;        // -shot <datei.bmp>: ganze Karte als Bild speichern und beenden, setzt -background
    // -shot-at <bild>: statt der ganzen Karte das Bild des Ablaufs (Einschalten, -start, -keys) bei diesem Bild
    // aufnehmen, ohne Echtzeit so schnell wie möglich gespielt (Galerie, tools/shots.ps1).
    int shot_at = -1;
    // Anzeige (HANDBUCH.md Abschnitt 5 bis 7). -mode window|borderless|exclusive: Startmodus und Ziel von Alt+Enter,
    // ohne -mode gilt der zuletzt gespeicherte; -borders blur|black; -integer on|off; -renderer d3d11|warp.
    std::optional<DisplayMode> mode;
    BorderMode border = BorderMode::Blur;
    bool integer_scale = true;
    std::string renderer = "d3d11";  // -renderer d3d11|warp (platform/presenter.h)
    // Szenenablauf (engine/game): -start <prüfpunkt> Einstieg aus dem Orakel (nur Entwicklung), -hz 50|60 Logik-Takt,
    // -sram <datei.srm> Spielstände, -keys "<bild>:<taste>[:<bilder>],..." Testkanal für Tasten.
    std::string start;
    int logic_hz = 60;
    std::wstring sram;
    std::string keys;
    // Schneller Einstieg zum Iterieren (engine/game/headless.h): alles kopflos, ohne Echtzeit, Bild und Ton.
    std::wstring keys_file;  // -keys @<datei>: die Tastenliste aus einer Datei statt aus der Kommandozeile
    int goto_frame = -1;     // -goto <bild>: bis zu diesem Bild vorspielen, dann normal im Fenster weiter
    std::vector<int> shots;  // -shots <bild,...> mit -shot: je Bild <name>-<bild>.bmp in einem Lauf, aufsteigend
    std::wstring load;       // -load <1 bis 9|datei>: mit diesem Entwickler-Spielstand beginnen (game/dev_slots.h)
    int speed = 1;           // -speed 1|2|4|8|16: Startstufe des Zeitraffers (debug/debug_keys.h)
    bool help = false;       // -help: Schalter ins Protokoll (ohne -background auch als Meldung)
    // -skipintro on|off: Logo, Titelaufbau und Vorspann überspringen (game/game.h). Ohne Angabe: an, im
    // Hintergrundmodus (Tests, Galerie) aus, damit der Ablauf wie im Original bleibt.
    std::optional<bool> skip_intro;
    std::wstring error;  // nicht leer: Aufruf fehlerhaft
};

Options parse_options(const std::vector<std::wstring>& args);

// Text zu -help: alle Schalter.
const char* usage_text();
// Dateiname eines Bildes der Reihe -shots: "a.bmp" und 70 ergeben "a-70.bmp".
std::wstring shot_file(const std::wstring& shot, int frame);

// Name eines Anzeigemodus wie auf der Kommandozeile und in evermore.ini ("window", "borderless", "exclusive").
std::optional<DisplayMode> parse_display_mode(const std::wstring& v);
const wchar_t* display_mode_name(DisplayMode m);

}  // namespace evermore

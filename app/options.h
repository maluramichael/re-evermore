#pragma once
// Kommandozeile der Engine. Reine Funktion, damit der Test sie ohne Prozess prüfen kann.
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "game/volumes.h"
#include "platform/display.h"
#include "world/room.h"

namespace evermore {

struct Options {
    bool background = false;  // -background: Hintergrundmodus, setzt EVERMORE_BACKGROUND für Kindprozesse
    bool god_mode = false;    // -godmode on|off: Junge und Hund sterben nicht (game/game.h)
    // Schaufenster (HANDBUCH.md Abschnitt 31, engine/autopilot/showcase.h): -showcase spielt die Route sichtbar in
    // einem Fenster ohne Fokus; die Route ist die neben dem Programm oder die von -autopilot.
    // -showcase-window <x>,<y>,<b>,<h>: Außenmaß in echten Pixeln; -showcase-speed 1..128 oder max; -showcase-sound:
    // Ton; -showcase-hold: am Ende offen lassen (sonst endet der Lauf nach rund 10 s).
    bool showcase = false;
    bool showcase_sound = false;
    bool showcase_hold = false;
    // -showcase-nomusic: the run without the songs, sound effects stay (for videos, with -showcase[-record]).
    bool showcase_nomusic = false;
    // -showcase-record <datei.mp4>: derselbe Lauf als Video mit Ton, ohne Fenster (engine/autopilot/record.h).
    std::wstring showcase_record;
    bool hidden = false;      // -background ausdrücklich: auch das Schaufenster bleibt versteckt
    double quit_after = -1;   // -quit <s>: nach s Sekunden beenden (unbeaufsichtigte Läufe), setzt -background
    std::wstring rom;         // -rom <datei>: ROM prüfen; mit -check nur prüfen und beenden
    bool check_only = false;  // -check
    bool version = false;     // -version
    std::optional<int> room;  // -room <id>: Kartenansicht dieser Karte (0 bis 126) statt Einschalten
    std::wstring shot;        // -shot <datei.bmp>: ganze Karte als Bild speichern und beenden, setzt -background
    // -shot-at <bild>: statt der ganzen Karte das Bild des Ablaufs (Einschalten, -start, -keys) bei diesem Bild
    // aufnehmen, ohne Echtzeit so schnell wie möglich gespielt (Galerie, tools/shots.py).
    int shot_at = -1;
    // Anzeige (HANDBUCH.md Abschnitt 5 bis 7). -mode window|borderless|exclusive: Startmodus und Ziel von Alt+Enter,
    // ohne -mode gilt der zuletzt gespeicherte; -borders blur|black; -integer on|off; -renderer auto|d3d9|gdi.
    std::optional<DisplayMode> mode;
    BorderMode border = BorderMode::Blur;
    bool integer_scale = true;
    std::string renderer = "auto";  // -renderer auto|d3d9|gdi (platform/window.h)
    // Szenenablauf (engine/game): -start <prüfpunkt> Einstieg aus dem Orakel (nur Entwicklung), -hz 50|60 Logik-Takt,
    // -sram <datei.srm> Spielstände, -keys "<bild>:<taste>[:<bilder>],..." Testkanal für Tasten.
    std::string start;
    int logic_hz = 60;
    int showcase_speed = 1;
    std::wstring sram;
    std::string keys;
    // Schneller Einstieg zum Iterieren (engine/game/headless.h): alles kopflos, ohne Echtzeit, Bild und Ton.
    std::wstring keys_file;  // -keys @<datei>: die Tastenliste aus einer Datei statt aus der Kommandozeile
    int goto_frame = -1;     // -goto <bild>: bis zu diesem Bild vorspielen, dann normal im Fenster weiter
    std::optional<Rect> showcase_window;
    std::vector<int> shots;  // -shots <bild,...> mit -shot: je Bild <name>-<bild>.bmp in einem Lauf, aufsteigend
    std::wstring load;       // -load <1 bis 9|datei>: mit diesem Entwickler-Spielstand beginnen (game/dev_slots.h)
    int speed = 1;           // -speed 1|2|4|8|16: Startstufe des Zeitraffers (debug/debug_keys.h)
    bool help = false;       // -help: Schalter ins Protokoll (ohne -background auch als Meldung)
    // -skipintro on|off: Logo, Titelaufbau und Vorspann überspringen (game/game.h). Ohne Angabe: an, im
    // Hintergrundmodus (Tests, Galerie) aus, damit der Ablauf wie im Original bleibt.
    std::optional<bool> skip_intro;
    bool cheats = false;  // -cheats on|off
    // -menukey <name>: Taste des internen Menüs (Vorgabe F10, ini [keys] menu); der Name wird erst beim Start geprüft.
    std::string lang;              // -lang english|german|french|spanish: Sprache der Dialoge
    game::VolumeSwitches volumes;  // -mastervolume, -musicvolume, -sfxvolume <0..100>
    std::string menu_key;
    // Breitbild (#3726): -wide on|off mehr Karte links und rechts (Vorgabe an, im Hintergrundmodus und bei Aufnahmen
    // aus), -hud edges|center das HUD an den Rändern oder in der Mitte (Vorgabe Ränder).
    std::optional<bool> wide;
    std::optional<bool> hud_edges, wide_spell_targets;
    int ui_scale = 1;  // -uiscale 1..4: Maßstab des HUD am Rand (ui_scale in der Einstellungsdatei, HANDBUCH 10)
    // -autopilot <ordner>: die Route dieses Ordners (tests/playthrough) ab dem Einschalten kopflos durchspielen und
    // beenden (engine/autopilot), Exitcode 0 nur ohne Abbruch und ohne Zweig ohne Nachbau. Setzt -background; mit
    // -shot <datei.bmp> je Wegmarke <name>-<marke>.bmp.
    std::wstring autopilot;
    // -autopilot-shift <abschnitt>:<von>-<bis>[:<letzter abschnitt>] (autopilot.h, shift_section).
    int shift_section = 0, shift_first = 0, shift_last = 0, shift_to = 0;
    std::wstring error;  // nicht leer: Aufruf fehlerhaft
};

Options parse_options(const std::vector<std::wstring>& args);
Options start_options(const std::vector<std::wstring>& args, const std::filesystem::path& program_dir);

// Text zu -help: alle Schalter.
const char* usage_text();
// Dateiname eines Bildes der Reihe -shots: "a.bmp" und 70 ergeben "a-70.bmp".
std::wstring shot_file(const std::wstring& shot, int frame);
// Ebenso mit einem Namen: "a.bmp" und "02-labor" ergeben "a-02-labor.bmp".
std::wstring shot_file(const std::wstring& shot, const std::wstring& tag);

// Name eines Anzeigemodus wie auf der Kommandozeile und in evermore.ini ("window", "borderless", "exclusive").
std::optional<DisplayMode> parse_display_mode(const std::wstring& v);
const wchar_t* display_mode_name(DisplayMode m);
// The mode of the last run, as evermore.ini [display] window holds it (before that: mode, with the words above).
std::optional<DisplayMode> saved_display_mode(const std::filesystem::path& ini);
// The word of evermore.ini [display] window for a mode.
const char* display_mode_setting(DisplayMode m);

}  // namespace evermore

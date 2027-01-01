#pragma once
// Ein Spiel in evermore.exe: Daten aus der ROM, erste Szene (Einschalten, -room oder -start), Ton, Tastenbelegung
// aus evermore.ini und die Hauptschleife mit festem Logik-Takt. app/main.cpp legt nur das Fenster an und ruft das.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "core/span.h"

#include "game/menu_ui.h"

#include "game/game.h"
#include "game/game_audio.h"
#include "game/game_data.h"
#include "game/input.h"
#include "game/startup.h"
#include "gfx/image.h"
#include "platform/window.h"

namespace evermore::game {

struct SessionOptions {
    std::vector<std::uint8_t> rom;  // kopflose Europa-ROM
    std::filesystem::path rom_file;
    std::optional<int> room;     // -room: Kartenansicht dieser Karte statt Einschalten
    std::string start;           // -start: Prüfpunkt des Orakels
    int logic_hz = 60;           // -hz
    std::filesystem::path sram;  // -sram: Spielstände (.srm), leer = evermore.srm neben der Exe (nur im Fenster)
    std::string keys;            // -keys: Testkanal
    // Breitbild (#3726): mehr Karte links und rechts im Fenster, das HUD am Rand (sonst in der Mitte).
    bool wide = false;
    bool hud_at_edges = true;
    bool wide_spell_targets = false;
    int ui_scale = 1;                                  // Maßstab des HUD am Rand, 1 bis 4
    bool integer_scale = true, black_borders = false;  // Anzeige beim Start, für das Menü
    std::string menu_key;           // -menukey: Taste des internen Menüs, leer = die der ini oder F10
    std::string language;           // -lang: Sprache der Dialoge, leer = die der ROM
    VolumeSwitches volumes;         // over evermore.ini [sound]
    bool skip_intro = false;        // -skipintro: Logo, Titelaufbau und Vorspann überspringen (game/game.h)
    std::filesystem::path exe_dir;  // evermore.ini und Plätze
    // Schneller Einstieg (nur Entwicklung).
    std::filesystem::path keys_file;  // -keys @<datei>: Testkanal aus einer Datei statt aus keys
    std::wstring load;                // -load: Platz 1 bis 9 oder Platzdatei (game/startup.h)
    int goto_frame = -1;              // -goto: bis zu diesem Bild kopflos vorspielen
    int speed = 1;                    // -speed: Startstufe des Zeitraffers
    bool god_mode = false;            // -godmode (game/game.h)
    bool cheats = false;              // -cheats: tabs Cheats and Developer in the internal menu
};

class Session {
    struct Key {
        explicit Key() = default;
    };

public:
    explicit Session(Key) {}
    ~Session() { text_language() = nullptr; }
    // nullptr mit Fehlertext (kaputte Daten, Prüfpunkt fehlt, -keys falsch, .srm nicht lesbar).
    static std::unique_ptr<Session> create(SessionOptions options, std::string& error);
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    Image picture() const { return game_->picture(); }
    const Game& game() const { return *game_; }
    // Spielt im Fenster, bis es geschlossen wird oder quit_after Sekunden um sind (< 0: ohne Grenze).
    void run(Window& window, double quit_after);
    // Spielt kopflos (game/headless.h) nacheinander bis zu jedem Bild in frames (aufsteigend) und gibt dessen Bild an
    // save (-shot-at, -shots). false, wenn eins nicht kommt oder save false meldet.
    bool shoot(evermore::span<const int> frames, const std::function<bool(int frame, const Image&)>& save);

private:
    bool read_keys(const SessionOptions& o, std::string& error);
    // The menu's start values; the volumes go to the sound at once.
    void prepare_menu(const SessionOptions& o);
    // -load und -goto, in dieser Reihenfolge, stumm und ohne Bild.
    bool jump(const std::optional<LoadSource>& load, int goto_frame, std::string& error);
    // Reihenfolge: das Spiel zuerst abbauen (es ruft den Ton), dann den Ton, dann die Daten.
    std::vector<TextLanguage> languages_;  // Fassungen neben der ROM
    std::unique_ptr<GameData> data_;
    std::unique_ptr<GameAudio> audio_;
    std::unique_ptr<Game> game_;
    std::optional<KeyScript> script_;
    // Wohin gespeicherte Spiele gehen (leer: nirgends) und wie viele davon schon dort sind.
    std::filesystem::path save_file_;
    int written_ = 0;
    void keep_saves(bool was_loading);
    int logic_hz_ = 60;
    // Breitbild einer Aufnahme (-wide on): 16:9 bei Höhe 224.
    WideSpec shot_spec() const;
    MenuStart menu_start_;  // Anfangswerte der Einstellungen im Menü, aus SessionOptions
    int speed_ = 1;
};

}  // namespace evermore::game

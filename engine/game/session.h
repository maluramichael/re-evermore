#pragma once
// Ein Spiel in evermore.exe: Daten aus der ROM, erste Szene (Einschalten, -room oder -start), Ton, Tastenbelegung
// aus evermore.ini und die Hauptschleife mit festem Logik-Takt. app/main.cpp legt nur das Fenster an und ruft das.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "game/game.h"
#include "game/game_audio.h"
#include "game/game_data.h"
#include "game/input.h"
#include "gfx/image.h"
#include "platform/window.h"

namespace evermore::game {

struct SessionOptions {
    std::vector<std::uint8_t> rom;  // kopflose Europa-ROM
    std::filesystem::path rom_file;
    std::optional<int> room;        // -room: Kartenansicht dieser Karte statt Einschalten
    std::string start;              // -start: Prüfpunkt des Orakels
    int logic_hz = 60;              // -hz
    std::filesystem::path sram;     // -sram: Spielstände (.srm), leer = keine
    std::string keys;               // -keys: Testkanal
    bool skip_intro = false;        // -skipintro: Logo, Titelaufbau und Vorspann überspringen (game/game.h)
    std::filesystem::path exe_dir;  // evermore.ini und Plätze
};

class Session {
    struct Key {
        explicit Key() = default;
    };

public:
    explicit Session(Key) {}
    // nullptr mit Fehlertext (kaputte Daten, Prüfpunkt fehlt, -keys falsch, .srm nicht lesbar).
    static std::unique_ptr<Session> create(SessionOptions options, std::string& error);
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    Image picture() const { return game_->picture(); }
    // Spielt im Fenster, bis es geschlossen wird oder quit_after Sekunden um sind (< 0: ohne Grenze).
    void run(Window& window, double quit_after);
    // Spielt ohne Echtzeit bis zum Bild frame der Szene und gibt dessen Bild zurück (Galerie, -shot-at); leer, wenn
    // das Fenster vorher zugeht oder das Bild in kMaxShotSteps Logikbildern nicht kommt.
    std::optional<Image> shoot(Window& window, int frame);

private:
    // Reihenfolge: das Spiel zuerst abbauen (es ruft den Ton), dann den Ton, dann die Daten.
    std::unique_ptr<GameData> data_;
    std::unique_ptr<GameAudio> audio_;
    std::unique_ptr<Game> game_;
    std::optional<KeyScript> script_;
    int logic_hz_ = 60;
};

}  // namespace evermore::game

#pragma once
// Ablauf plus Entwicklerwerkzeuge: Tastatur auf Pad, Pause, Einzelbild, schneller Vorlauf, Ebenen ausblenden,
// Einblendung, Schnappschüsse in neun Plätzen (im Speicher, dazu als Datei über game/devstate.h) und Neustart der
// Szene. Die Uhr steht außerhalb: update() bekommt, wie viele Logikbilder fällig sind, damit Tests den Ablauf ohne
// Echtzeit durchspielen.
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "debug/debug_keys.h"
#include "debug/overlay.h"
#include "game/flow.h"
#include "game/input.h"
#include "gfx/image.h"

namespace evermore::game {

struct GameSetup {
    int logic_hz = 60;
    KeyMap keys = KeyMap::defaults();
    std::function<void(int song)> play_song;  // leer: stumm
    std::function<void(int frame)> on_frame;  // nach jedem Durchlauf mit dem Bild der Szene (Ton), leer: nichts
    std::function<void(const SoundCommand&)> send_sound;  // Kommando der Szene an den Ton, leer: keins
    std::filesystem::path devstate_dir;                   // leer: Plätze nur im Speicher
    std::string start;                                    // womit der Ablauf beginnt, für die Platz-Dateien
};

// Gibt die neuen Kommandos der laufenden Szene an den Ton weiter (Scene::sounds). Nach einem Sprung (Laden,
// Neustart, Nachspielen) gelten die schon vorhandenen als geschickt, auch wenn die neue Szene an derselben Adresse
// liegt; beim Wechsel im Spieltakt beginnt die neue Szene bei 0.
class SoundForward {
public:
    void sync(const Scene& s, bool jumped, const std::function<void(const SoundCommand&)>& send);

private:
    const Scene* scene_ = nullptr;
    std::size_t sent_ = 0;
};

class Game {
public:
    Game(const GameData& data, std::unique_ptr<Scene> first, GameSetup setup);

    // Ein Durchlauf der Hauptschleife ohne Warten: Entwicklertasten auswerten, dann so viele Logikbilder, wie
    // logic_steps (game/clock.h) aus due macht, mit den Pad-Tasten aus keys.
    void update(const debug::KeyDown& keys, int due);
    // Bild aus dem PpuState der Szene (mit ausgeblendeten Ebenen) und, wenn an, die Einblendung darüber.
    Image picture() const;

    const Flow& flow() const { return flow_; }
    const debug::DebugState& debug_state() const { return debug_; }
    const std::string& message() const { return message_; }
    void set_rates(double fps, double logic_rate) {
        fps_ = fps;
        logic_rate_ = logic_rate;
    }
    // Wird vor jedem Logikbild mit dessen Bildnummer gerufen (Testkanal -keys).
    void set_before_step(std::function<void(int frame)> f) { before_step_ = std::move(f); }

private:
    void save_slot();
    void load_slot();
    void sync_song();
    // Neue Kommandos der Szene an den Ton; nach Laden und Neustart gelten die schon vorhandenen als geschickt.
    void sync_sounds(bool jumped);
    debug::OverlayInfo overlay_info() const;

    Flow flow_;
    GameSetup setup_;
    debug::DebugInput debug_input_;
    debug::DebugState debug_;
    std::array<std::optional<Snapshot>, debug::kDevSlots> slots_;
    std::string message_;
    int song_ = -1;  // läuft gerade (-1: noch keins gestartet)
    SoundForward sounds_;
    bool fast_ = false;
    double fps_ = 0, logic_rate_ = 0;
    std::function<void(int frame)> before_step_;
};

}  // namespace evermore::game

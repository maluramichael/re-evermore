#pragma once
// Ablauf plus Entwicklerwerkzeuge: Tastatur auf Pad, Pause, Einzelbild, schneller Vorlauf und Geschwindigkeitsstufen,
// Ebenen ausblenden, Einblendung, neun Plätze (game/dev_slots.h: im Speicher, dazu als Datei mit Vorschaubild) mit
// Menü (Esc), Laden aus Dateien verteilt über mehrere Durchläufe und Neustart der Szene. Tasten: debug/debug_keys.h.
// Die Uhr steht außerhalb: update() bekommt, wie viele Logikbilder fällig sind, damit Tests den Ablauf ohne Echtzeit
// durchspielen.
//
// Ton (game/sound_sink.h): jedes Logikbild treibt ihn um eine Taktlänge, mit den Kommandos und dem Lied der Szene aus
// diesem Bild. Jeder Sprung (Start, Überspringen, Laden, Neustart, -goto, -load) geht über Game::jumped().
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "debug/debug_keys.h"
#include "debug/overlay.h"
#include "debug/slot_menu.h"
#include "game/dev_slots.h"
#include "game/flow.h"
#include "game/input.h"
#include "game/replay.h"
#include "game/sound_sink.h"
#include "game/teleport.h"
#include "gfx/image.h"

namespace evermore::game {

struct GameSetup {
    int logic_hz = 60;
    KeyMap keys = KeyMap::defaults();
    SoundSink* sound = nullptr;          // Ton, nullptr: stumm; muss länger leben als das Game
    std::filesystem::path devstate_dir;  // leer: Plätze nur im Speicher
    std::string start;                   // womit der Ablauf beginnt, für die Platz-Dateien
    std::string rom;  // SHA1 der geladenen ROM, für die Platz-Dateien (Plätze anderer ROMs lädt das Spiel nicht)
    // Zeit je Durchlauf für das Nachspielen eines Platzes aus einer Datei; 0: ein Logikbild je Durchlauf (Tests).
    double replay_budget_ms = 10.0;
    // Logo, Titelaufbau und Vorspann überspringen (Einstellung "Intro überspringen"): der Film läuft Bild für Bild wie
    // im Original, nur ohne Echtzeit und ohne Bild; der Titel erscheint bei "Press START", der Vorspann endet auf
    // Karte 70. Aus: alles wie im Original (Tests, Orakel-Vergleich). Esc überspringt einen laufenden Film auch
    // mit false (statt das Menü der Plätze zu öffnen).
    bool skip_intro = false;
    IntroSeam intro_seam;  // nur Vergleich mit dem Orakel (game/flow.h), leer im Spiel
    PassSeam map_seam;     // ebenso (scene/script_map.h)
    SearchSeam search_seam;
    bool god_mode = false;  // -godmode: Junge und Hund sterben nicht (scene/player.h)
    // Sprung beim Start (-goto, -load): bis unmute() geht nichts an den Ton, auch kein Logikbild.
    bool muted = false;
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
    Game(GameData&&, std::unique_ptr<Scene>, GameSetup) = delete;  // hält eine Referenz auf die Daten

    using GamepadReader = std::function<re::GamepadState()>;
    // Sample the optional controller once per logic step, including catch-up and fast forward.
    // The menu and slot replay take no live input for the scene.
    void update(const debug::KeyDown& keys, int due, const GamepadReader& read = {});
    // Bild aus dem PpuState der Szene (mit ausgeblendeten Ebenen) und darüber Ladeanzeige, Menü, Einblendung oder
    // die letzte Meldung.
    // want_w > 256: Breitbild, wo die Szene es kann (Kartenbild), sonst das Bild des Originals.
    Image picture(const WideSpec& spec = {}) const;

    const Flow& flow() const { return *flow_; }
    const GameData& data() const { return data_; }
    const debug::DebugState& debug_state() const { return debug_; }
    void close_menu() { debug_.menu = false; }
    const DevSlots& slots() const { return slots_; }
    const std::string& message() const { return message_; }
    // Die Meldung ist noch zu sehen (auch ohne Einblendung, etwa zwei Sekunden Logik-Takt).
    bool message_visible() const { return message_ttl_ > 0; }
    // Ein Platz wird gerade aus einer Datei nachgespielt; Fortschritt 0 bis 100.
    bool loading() const { return load_ != nullptr; }
    int load_percent() const;
    void set_rates(double fps, double logic_rate) {
        fps_ = fps;
        logic_rate_ = logic_rate;
    }
    // Wird vor jedem Logikbild mit dessen Bildnummer gerufen (Testkanal -keys).
    void set_before_step(std::function<void(int frame)> f) { before_step_ = std::move(f); }
    // Stufe des Zeitraffers wie mit + und - (eine der debug::kSpeeds).
    void set_speed(int speed) { debug_.speed = speed; }
    void set_skip_intro(bool on) { setup_.skip_intro = on; }
    // Einstellungen aus dem internen Menü (game/menu_ui): God Mode, Taste des Menüs, Einblendung.
    void set_god_mode(bool on);
    void set_spell_target_width(int width) { flow_->set_spell_target_width(width); }
    void set_max_damage(bool on) { flow_->set_max_damage(on); }
    void set_walk_through_walls(bool on) { flow_->set_walk_through_walls(on); }
    void disable_cheats();
    void set_menu_key(int vk) { debug_input_.set_menu_key(vk); }
    // Keyboard keys of the pad buttons.
    const KeyMap& keys() const { return setup_.keys; }
    void set_pad_keys(Pad pad, std::vector<int> codes) { setup_.keys.set_keys(pad, std::move(codes)); }
    int menu_key() const { return debug_input_.menu_key(); }
    void set_overlay(bool on) { debug_.overlay = on; }
    // Das Menü der Plätze zeichnet das Fenster als Überlagerung (ui/internal_menu), nicht ins Bild.
    void set_external_menu(bool on) { external_menu_ = on; }
    // Von vorn: der Lauf beginnt wieder an seinem Anfang (Einschalten, bei -start der Prüfpunkt), das Menü geht zu.
    void restart_game();
    // Teleporter of the F10 menu: closes the menu and goes to the map with that equipment (game/teleport.h). false
    // with a message when the map or a new game cannot be built; the menu then stays open.
    bool teleport(int map, Kit kit);
    bool can_use_party_cheat() const { return !loading() && flow_->can_use_party_cheat(); }
    void use_party_cheat(PartyCheat cheat, const char* confirmation);
    // Zeilen, Vorschau und Meldung des Menüs der Plätze.
    debug::SlotMenuView menu_view() const;
    // Stellt den Stand aus gespeicherten Eingaben her (-load): wie das Laden aus der Datei, aber am Stück und ohne
    // Anzeige. slot 1 bis 9 merkt ihn auch im Speicher und wählt ihn (F9 lädt dann sofort), 0: keiner.
    void restore(const std::vector<std::uint16_t>& inputs, int slot);
    // Error message on a rejected file replay, nullptr on success.
    const char* restore_slot(const DevState& state, int slot);
    // Stand im Speicher merken und wieder herstellen (Autopilot: Einstieg mitten in der Route).
    Snapshot snapshot() const { return flow_->save(); }
    void load(const Snapshot& s) {
        flow_->load(s);
        jumped();
    }
    // Ton ein nach dem Sprung beim Start (GameSetup::muted).
    void unmute();

private:
    // Laden eines Platzes aus der Datei: erst die Läufe lesen (reader), dann in einem eigenen Ablauf nachspielen
    // (replay), beides in Portionen. Der laufende Ablauf bleibt bis zum Ende unberührt (Abbruch verwirft nur den
    // neuen).
    struct PendingLoad {
        int slot = 1;
        std::unique_ptr<Flow> flow;
        std::unique_ptr<DevStateReader> reader;  // nullptr, sobald gelesen
        std::optional<Replay> replay;
        DevStateMeta meta;
        Sram card;
    };

    // Esc neu gedrückt während ein Film läuft: der Film wird übersprungen, Esc gehört dann nicht dem Menü.
    bool film_skip_requested(const debug::KeyDown& keys);
    void skip_film();
    bool apply(const debug::DebugActions& a);
    void run_steps(const debug::KeyDown& keys, int steps, const GamepadReader& read);
    bool hold_cue(const SoundSink& sound);
    std::uint16_t pad(const debug::KeyDown& keys, const GamepadReader& read);
    void save_slot();
    std::unique_ptr<Flow> replay_flow() const;
    void accept_replay(std::unique_ptr<Flow> candidate, int slot);
    void remove_slot();
    // true, wenn der Stand sofort geladen ist (aus dem Speicher); aus einer Datei beginnt das Nachspielen.
    bool load_slot();
    void continue_load(const debug::KeyDown& keys);
    void end_load(std::string message);
    void set_message(std::string text);
    // Nach jedem Sprung des Ablaufs, die einzige Stelle dafür: der Ton beginnt neu (SoundSink::reset), die Kommandos
    // davor gelten als geschickt, das Lied der Stelle startet.
    void jumped();
    // Der Ton, wenn er gerade etwas bekommen soll, sonst nullptr.
    SoundSink* sink() const { return setup_.muted ? nullptr : setup_.sound; }
    // Lied und neue Kommandos der Szene an den Ton; nach einem Sprung gelten die vorhandenen Kommandos als geschickt.
    void sync_song();
    void want_song(int want);
    void sync_sounds(bool jumped);
    debug::OverlayInfo overlay_info() const;

    const GameData& data_;
    GameSetup setup_;
    std::unique_ptr<Flow> flow_;
    debug::DebugInput debug_input_;
    bool external_menu_ = false;
    debug::DebugState debug_;
    DevSlots slots_;
    std::unique_ptr<PendingLoad> load_;
    std::unique_ptr<FieldStage> new_game_;  // the teleporter's new game, built on its first use
    std::string message_;
    int message_ttl_ = 0;         // fällige Takte, die die Meldung noch zu sehen ist
    bool hold_pad_ = false;       // nach Menü oder Laden: beim nächsten Logikbild gehaltene Pad-Tasten merken
    std::uint16_t held_pad_ = 0;  // diese gehen erst nach dem Loslassen wieder ans Spiel
    int song_ = -1;               // dem Ton zuletzt gemeldet (-1: noch keins)
    int cue_phase_ = -1;          // PAL clock remainder, negative outside a timed cue
    SoundForward sounds_;
    bool fast_ = false;
    bool esc_down_ = false;      // Esc im letzten Durchlauf unten (Flanke)
    bool esc_consumed_ = false;  // Esc hat einen Film übersprungen: das Menü sieht es erst nach dem Loslassen
    double fps_ = 0, logic_rate_ = 0;
    std::function<void(int frame)> before_step_;
};

}  // namespace evermore::game

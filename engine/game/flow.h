#pragma once
// Szenenablauf in Spielreihenfolge: Logo und Titel, mit START die Namenseingabe (mit gültigem Spielstand vorher das
// Lademenü), danach die erste Karte des Vorspanns. Ein Schritt ist ein Logikbild; der Takt (50 oder 60 Hz) und die
// Entwicklertasten liegen darüber (game/game.h).
//
// Schnappschüsse für die Entwicklung: der ganze Zustand des Ablaufs ist die aktuelle Szene (Zustand und SNES-Ausgabe)
// plus Zähler. Dazu merkt sich der Ablauf alle Eingaben seit dem Start; damit lässt sich ein Stand auch nach einem
// Neustart des Programms wieder herstellen (game/devstate.h), solange die Szenen deterministisch sind.
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "game/game_data.h"
#include "game/scene.h"

namespace evermore::game {

struct Snapshot {
    std::unique_ptr<Scene> scene;
    std::unique_ptr<Scene> entry;  // Stand beim Eintritt in die Szene (Neustart der Szene)
    std::vector<std::uint16_t> inputs;
    std::size_t entry_ticks = 0;
    bool memory_only = false;
};

// Prüfnaht Namenseingabe -> Vorspann, nur für den Vergleich mit einem Orakel-Lauf, das Spiel setzt sie nie: sie darf
// die Übergabe an den Vorspann angleichen, wo das Original von der Spielereingabe abhängt statt vom Spielzustand. Der
// Bildtakt der Figurenschleife $0F38 beim Verlassen des Titels hängt im Original davon ab, wann START kommt und wie
// viele Takte bis dahin verloren gingen; der Ablauf baut verlorene Takte nicht nach (docs/plan.md), also gleicht der
// Vergleich ihn hier an, wie er auch die Eingabezeitpunkte des Orakels übernimmt (tests/test_e2e.cpp).
using IntroSeam = std::function<void(SceneCarry& carry)>;

// Bild des Titels mit "Press START" (Prüfpunkt 16-titel-press-start): bis dahin laufen Logo und Titelaufbau als Film.
constexpr int kTitlePressStartFrame = 2121;
// Mehr Logikbilder spielt skip_film nie (der ganze Vorspann hat gut 16000 Durchläufe).
constexpr int kMaxSkipSteps = 60000;

class Flow {
public:
    // first: erste Szene (Logo beim Einschalten oder ein Einstieg mitten im Slice). Die Karte des Vorspanns muss in
    // data geladen sein (GameData lädt sie immer). seam: leer im Spiel, siehe IntroSeam.
    Flow(const GameData& data, std::unique_ptr<Scene> first, IntroSeam seam = {});
    Flow(GameData&&, std::unique_ptr<Scene>, IntroSeam = {}) = delete;  // hält eine Referenz auf die Daten

    // Karte nach dem Vorspann: Prüfnaht je Durchlauf (scene/script_map.h), leer im Spiel.
    void set_map_seam(PassSeam seam, SearchSeam search = {}) {
        map_seam_ = std::move(seam);
        search_seam_ = std::move(search);
    }
    // -godmode für jede Karte dieses Ablaufs (game/field_stage.h).
    void set_god_mode(bool on);
    bool god_mode() const { return god_mode_; }
    void set_max_damage(bool on);
    void set_spell_target_width(int width) { spell_target_width_ = width; }
    int spell_target_width() const { return spell_target_width_; }
    bool max_damage() const { return max_damage_; }
    void set_walk_through_walls(bool on);
    bool walk_through_walls() const { return walk_through_walls_; }
    // Input-only slot files cannot replay an outside change to the run.
    void require_memory_slot() { memory_only_ = true; }
    void step(std::uint16_t buttons);
    // Was die laufende Szene und die verlassenen davor gemeldet haben (Scene::report); nur Diagnose, kein Teil
    // eines Schnappschusses.
    SceneReport report() const;
    const Scene& scene() const { return *scene_; }
    // Teleporter: the run goes on in this scene. Its inputs no longer lead there from the start, so saving a slot to a
    // file is off until the run is replayed or loaded from before.
    void teleport(std::unique_ptr<Scene> next) {
        enter(std::move(next));
        require_memory_slot();
    }
    bool can_use_party_cheat() const;
    bool use_party_cheat(PartyCheat cheat);
    bool memory_only() const { return memory_only_; }
    // Logikbilder seit dem Start des Ablaufs.
    std::size_t ticks() const { return inputs_.size(); }
    const std::vector<std::uint16_t>& inputs() const { return inputs_; }

    // A film runs that can be skipped: logo and title up to "Press START", the prologue up to the first map, or the
    // demo up to the logo.
    bool film_running() const;
    // Spielt den laufenden Film ohne Tasten und ohne Echtzeit zu Ende (genau die Logikbilder des Originals, nur nicht
    // gezeigt), also bis "Press START" bzw. bis zur Szene danach. Gibt die Zahl der Logikbilder zurück, 0 ohne Film.
    // Die Bilder stehen in inputs() wie alle anderen: Plätze und Nachspielen bleiben gleich.
    int skip_film();

    Snapshot save() const;
    void load(const Snapshot& s);
    // Die aktuelle Szene von vorn (Stand beim Eintritt).
    void restart_scene();
    // Vom ersten Stand aus mit diesen Eingaben neu durchspielen, am Stück.
    void replay(const std::vector<std::uint16_t>& inputs);
    // Erster Stand des Ablaufs: ein neuer Flow ab einer Kopie davon spielt einen Platz aus einer Datei nach, ohne
    // diesen Ablauf anzufassen (game/game.h, verteilt über mehrere Durchläufe, abbrechbar).
    const Scene& origin() const { return *origin_; }

private:
    std::unique_ptr<Scene> next_scene() const;
    std::unique_ptr<Scene> after_intro(const Scene& s) const;
    std::shared_ptr<const SceneCarry> intro_carry(const Scene& s) const;
    std::unique_ptr<Scene> field_scene(const Scene& s) const;
    void enter(std::unique_ptr<Scene> next);
    void apply_cheats(Scene& scene) const;
    bool walk_through_walls_ = false;

    const GameData& data_;
    IntroSeam seam_;
    PassSeam map_seam_;
    SearchSeam search_seam_;
    std::unique_ptr<Scene> origin_;  // erster Stand, für replay
    std::unique_ptr<Scene> scene_;
    std::unique_ptr<Scene> entry_;
    std::vector<std::uint16_t> inputs_;
    std::size_t entry_ticks_ = 0;
    bool god_mode_ = false;
    bool max_damage_ = false;
    int spell_target_width_ = 0;
    bool memory_only_ = false;
    SceneReport past_;  // verlassene Szenen
};

}  // namespace evermore::game

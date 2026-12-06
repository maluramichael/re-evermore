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
};

// Prüfnaht Namenseingabe -> Vorspann, nur für den Vergleich mit einem Orakel-Lauf, das Spiel setzt sie nie: sie darf
// die Übergabe an den Vorspann angleichen, wo das Original von der Spielereingabe abhängt statt vom Spielzustand. Der
// Bildtakt der Figurenschleife $0F38 beim Verlassen des Titels hängt im Original davon ab, wann START kommt und wie
// viele Takte bis dahin verloren gingen; der Ablauf baut verlorene Takte nicht nach (docs/plan.md), also gleicht der
// Vergleich ihn hier an, wie er auch die Eingabezeitpunkte des Orakels übernimmt (tests/test_e2e.cpp).
using IntroSeam = std::function<void(SceneCarry& carry)>;

class Flow {
public:
    // first: erste Szene (Logo beim Einschalten oder ein Einstieg mitten im Slice). Die Karte des Vorspanns muss in
    // data geladen sein (GameData lädt sie immer). seam: leer im Spiel, siehe IntroSeam.
    Flow(const GameData& data, std::unique_ptr<Scene> first, IntroSeam seam = {});
    Flow(GameData&&, std::unique_ptr<Scene>, IntroSeam = {}) = delete;  // hält eine Referenz auf die Daten

    void step(std::uint16_t buttons);
    const Scene& scene() const { return *scene_; }
    // Logikbilder seit dem Start des Ablaufs.
    std::size_t ticks() const { return inputs_.size(); }
    const std::vector<std::uint16_t>& inputs() const { return inputs_; }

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

    const GameData& data_;
    IntroSeam seam_;
    std::unique_ptr<Scene> origin_;  // erster Stand, für replay
    std::unique_ptr<Scene> scene_;
    std::unique_ptr<Scene> entry_;
    std::vector<std::uint16_t> inputs_;
    std::size_t entry_ticks_ = 0;
};

}  // namespace evermore::game

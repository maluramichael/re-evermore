#pragma once
// Szenenablauf in Spielreihenfolge: Logo und Titel, mit START die Namenseingabe (mit gültigem Spielstand vorher das
// Lademenü), danach die erste Karte des Vorspanns. Ein Schritt ist ein Logikbild; der Takt (50 oder 60 Hz) und die
// Entwicklertasten liegen darüber (game/game.h).
//
// Schnappschüsse für die Entwicklung: der ganze Zustand des Ablaufs ist die aktuelle Szene (Zustand und SNES-Ausgabe)
// plus Zähler. Dazu merkt sich der Ablauf alle Eingaben seit dem Start; damit lässt sich ein Stand auch nach einem
// Neustart des Programms wieder herstellen (game/devstate.h), solange die Szenen deterministisch sind.
#include <cstdint>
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

class Flow {
public:
    // first: erste Szene (Logo beim Einschalten oder ein Einstieg mitten im Slice). Die Karte des Vorspanns muss in
    // data geladen sein (GameData lädt sie immer).
    Flow(const GameData& data, std::unique_ptr<Scene> first);
    Flow(GameData&&, std::unique_ptr<Scene>) = delete;  // hält eine Referenz auf die Daten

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
    std::unique_ptr<Scene> field_scene(const Scene& s) const;
    void enter(std::unique_ptr<Scene> next);

    const GameData& data_;
    std::unique_ptr<Scene> origin_;  // erster Stand, für replay
    std::unique_ptr<Scene> scene_;
    std::unique_ptr<Scene> entry_;
    std::vector<std::uint16_t> inputs_;
    std::size_t entry_ticks_ = 0;
};

}  // namespace evermore::game

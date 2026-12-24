#pragma once
// Nachspielen gespeicherter Eingaben in Portionen: das Laden eines Platzes aus einer Datei (game/devstate.h) läuft
// über mehrere Durchläufe der Hauptschleife, jeder mit einem Zeitbudget, damit das Fenster nie hängt. Wann eine
// Portion endet, entscheidet der Aufrufer (stop); das Ergebnis ist dasselbe wie am Stück, weil jeder Schritt genau
// eine Eingabe in derselben Reihenfolge verarbeitet.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace evermore {
namespace game {

class Replay {
public:
    explicit Replay(std::vector<std::uint16_t> inputs) : inputs_(std::move(inputs)) {}

    // Spielt weiter, bis alles nachgespielt ist oder stop() true meldet. stop wird nach jedem Schritt gefragt, also
    // schafft jeder Aufruf mindestens einen Schritt. true, wenn danach alles nachgespielt ist.
    bool advance(const std::function<void(std::uint16_t)>& step, const std::function<bool()>& stop);
    bool done() const { return next_ >= inputs_.size(); }
    std::size_t position() const { return next_; }
    std::size_t size() const { return inputs_.size(); }
    // 0 bis 100; 100 erst, wenn alles nachgespielt ist.
    int percent() const;

private:
    std::vector<std::uint16_t> inputs_;
    std::size_t next_ = 0;
};

}  // namespace game
}  // namespace evermore

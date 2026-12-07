#pragma once
// Der Dschungel (Karten 56 und 92) Takt für Takt im Ablauftest (tests/test_e2e.cpp, Untergrenze dort): nach jedem
// Durchlauf die Figuren der Zeichenkette gegen den Mitschnitt der Durchläufe (field/trace-s11/passes.txt, Format in
// secret-of-evermore-re tools/mesen/intro_trace.lua): Lage, Zellwort, Metasprites, +$10, +$12 und Blick. Dazu der
// Zufall vor den Figuren jedes Durchlaufs aus rng.txt des Mitschnitts fight/jungle-s11 (combat_probe.py): die
// Leerlaufschleife dreht ihn noch nach dem Bildende weiter, trace.csv reicht hier nicht.
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include "core/bytes.h"

namespace evermore::test {

// Die Karten mit diesen Nähten: der südliche Dschungel (56) und die Karte der Raptoren dahinter (92).
constexpr bool e2e_jungle_map(int map) {
    return map == 56 || map == 92;
}

class JungleCheck {
public:
    bool load(const std::filesystem::path& passes);
    void load_rng(const std::filesystem::path& rng);  // ohne Datei bleibt rng_before leer
    // Die vier Wörter vor dem ersten Zug der Figuren im letzten Bild von from bis vor to, das welche hat (Format von
    // set_trace_rng).
    std::optional<std::uint64_t> rng_before(int from, int to) const;
    bool loaded() const { return !want_.empty(); }
    // Die Figuren eines Abbilds als "Adresse:x/y/+$3C/oben/unten/+$10/+$12/+$22", mit Komma getrennt.
    static std::string figures(Bytes wram);
    // Nach dem Durchlauf mit dem Zähler tick: got gegen den Beginn des nächsten im Mitschnitt.
    void pass(std::uint32_t tick, Bytes wram_before);
    int passes() const { return passes_; }
    int bad() const { return bad_; }
    std::uint32_t first_tick() const { return first_tick_; }  // erster abweichender Takt, nur mit bad() > 0
    const std::string& first() const { return first_; }

private:
    std::map<std::uint32_t, std::string> want_;  // Takt -> Feld ent= der Zeile
    std::map<int, std::uint64_t> rng_;           // Bild -> Zufall vor den Figuren
    int passes_ = 0, bad_ = 0;
    std::uint32_t first_tick_ = 0;
    std::string first_;
};

}  // namespace evermore::test

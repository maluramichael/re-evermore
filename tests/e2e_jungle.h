#pragma once
// Der Dschungel (Karte 56) Takt für Takt im Ablauftest (tests/test_e2e.cpp): nach jedem Durchlauf die Figuren der
// Zeichenkette gegen den Mitschnitt der Durchläufe (field/trace-slice/passes.txt, Format in
// secret-of-evermore-re tools/mesen/intro_trace.lua): Lage, Zellwort, Metasprites, +$10, +$12 und Blick.
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

#include "core/bytes.h"

namespace evermore::test {

class JungleCheck {
public:
    bool load(const std::filesystem::path& passes);
    bool loaded() const { return !want_.empty(); }
    // Die Figuren eines Abbilds als "Adresse:x/y/+$3C/oben/unten/+$10/+$12/+$22", mit Komma getrennt.
    static std::string figures(Bytes wram);
    // Nach dem Durchlauf mit dem Zähler tick: got gegen den Beginn des nächsten im Mitschnitt.
    void pass(std::uint32_t tick, Bytes wram_before);
    int passes() const { return passes_; }
    int bad() const { return bad_; }
    const std::string& first() const { return first_; }

private:
    std::map<std::uint32_t, std::string> want_;  // Takt -> Feld ent= der Zeile
    int passes_ = 0, bad_ = 0;
    std::string first_;
};

}  // namespace evermore::test

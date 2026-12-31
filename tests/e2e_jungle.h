#pragma once
// Der Dschungel (Karten 56 und 92) Takt für Takt im Ablauftest (tests/test_e2e.cpp): nach jedem Durchlauf die Figuren
// der Zeichenkette gegen den Mitschnitt der Durchläufe (field/trace-s11/passes.txt, Format in secret-of-evermore-re
// tools/mesen/intro_trace.lua): Lage, Zellwort, Metasprites, +$10, +$12 und Blick. Dazu aus dem Mitschnitt
// fight/jungle-s11: der Zufall vor den Figuren jedes Durchlaufs (rng.txt, combat_probe.py; die Leerlaufschleife dreht
// ihn noch nach dem Bildende weiter, trace.csv reicht hier nicht), wie weit die Leerlaufschleife im Bild kommt
// (search.txt, tools/oracle/search_count.py), aus frames.bin einmal der Zeitgeber $0E9A, die Halter des Jungen und die
// Geschosse: der Junge wirft dem Hund den Stock ($90DEBF).
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include "core/bytes.h"
#include "fight_frames.h"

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
    void load_search(const std::filesystem::path& search) { search_ = load_idle_search(search); }
    std::optional<IdleSearch> search(int frame) const;  // Leerlaufschleife des Bilds
    bool load_frames(const std::filesystem::path& frames);
    std::optional<std::uint16_t> timer(int frame) const;  // $0E9A am Ende des Bilds (frames.bin)
    bool loaded() const { return !want_.empty(); }
    // Die Figuren eines Abbilds als "Adresse:x/y/+$3C/oben/unten/+$10/+$12/+$22", mit Komma getrennt.
    static std::string figures(Bytes wram);
    // Nach dem Durchlauf mit dem Zähler tick: got gegen den Beginn des nächsten im Mitschnitt.
    void pass(std::uint32_t tick, Bytes wram_before);
    // Zahl der Skripte, die den Jungen halten (+$3E), nach dem Durchlauf gegen das Ende des Bilds frame.
    void refs(int frame, Bytes wram_before);
    int ref_passes() const { return ref_passes_; }
    int ref_bad() const { return ref_bad_; }
    const std::string& ref_first() const { return ref_first_; }
    // Die Effektliste ($6387) nach dem Durchlauf gegen das Ende des Bilds frame, in dem er im Original endet: gezählt
    // und verglichen, wenn auf einer der beiden Seiten ein Platz belegt ist.
    void shots(int frame, Bytes wram_before);
    // Every figure of the chain word by word (up to +$8C, without the sort key +$84) after the pass against the end of
    // frame, and the two words of the low HP warning, with timer also $0E9A (only once the seam has set it,
    // docs/slice/takt.md).
    void blocks(int frame, Bytes wram_before, bool timer);
    int block_passes() const { return block_passes_; }
    int warning_bad() const;  // differences in the words of the low HP warning
    int block_bad() const { return static_cast<int>(block_fields_.size()); }
    std::string block_report() const;  // the differing fields, each with its count and first difference
    int timer_passes() const { return timer_passes_; }
    int timer_bad() const { return timer_bad_; }
    const std::string& timer_first() const { return timer_first_; }
    int passes() const { return passes_; }
    int bad() const { return bad_; }
    const std::string& first() const { return first_; }
    int shot_passes() const { return shot_passes_; }
    int shot_bad() const { return shot_bad_; }
    const std::string& shot_first() const { return shot_first_; }

private:
    std::map<std::uint32_t, std::string> want_;  // Takt -> Feld ent= der Zeile
    std::map<int, std::uint64_t> rng_;           // Bild -> Zufall vor den Figuren
    std::map<int, IdleSearch> search_;           // Bild -> Leerlaufschleife
    FightFrames frames_;
    int passes_ = 0, bad_ = 0;
    int ref_passes_ = 0, ref_bad_ = 0;
    int shot_passes_ = 0, shot_bad_ = 0;
    struct FieldDiff {
        int count = 0;
        std::string first;
    };
    std::map<std::string, FieldDiff> block_fields_;  // "4E89+3E" -> differences
    int block_passes_ = 0, timer_passes_ = 0, timer_bad_ = 0;
    std::string timer_first_;
    std::string first_, ref_first_, shot_first_;
};

}  // namespace evermore::test

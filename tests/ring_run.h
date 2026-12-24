#pragma once
// Ein Mesen-Lauf des Ringmenüs (secret-of-evermore-re tools/field/ring_probe.py): frames.bin (WRAM-Ausschnitte je
// Bild), ring.txt (Zeichnungen, Texte, Klänge) und ein voller WRAM-Abzug als Grundlage für alles, was die
// Ausschnitte nicht enthalten.
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "re/filesystem.h"
#include "re/optional.h"

#include "menu/ring_geometry.h"

namespace evermore {
namespace test {

// Ein Durchgang der Ringschleife: was zwischen zwei Zeichnungen des HUD-Kopfs ($8FC615) geschah. frame ist das Bild,
// in dem er begann (ein Durchgang kann über ein Bildende laufen).
struct RingPass {
    int frame = 0;
    std::map<int, menu::RingPoint> icons;  // Eintrag -> Bildschirm
    re::optional<menu::RingPoint> cursor;
};

struct RingText {
    int frame = 0;
    std::string text;
};

class RingRun {
public:
    // false, wenn eine Datei fehlt.
    bool load(const re::fs::path& dir);

    int first_frame() const { return frames_.empty() ? 0 : frames_.begin()->first; }
    int last_frame() const { return frames_.empty() ? 0 : frames_.rbegin()->first; }
    bool has_frame(int frame) const { return frames_.count(frame) != 0; }
    // Voller Arbeitsspeicher am Ende von Bild frame (Grundlage mit den Ausschnitten des Bildes darüber).
    const std::vector<std::uint8_t>& wram(int frame);
    std::uint16_t word(int frame, std::uint16_t address);

    const RingPass* pass(int frame) const;
    // Bilder, in denen die Ringschleife etwas tut: Durchgänge, Verlassen für eine Seite, Schließen.
    bool steps(int frame) const { return steps_.count(frame) != 0; }
    bool opens(int frame) const { return opens_.count(frame) != 0; }  // $8EA0B3

    std::vector<std::pair<int, int>> sounds;  // (Bild, Klang) aus dem Ringcode (Bank $8E)
    std::vector<RingText> texts;              // Titelzeilen des Rings
    int icon_draws = 0, cursor_draws = 0;

private:
    void read_log(const re::fs::path& path);
    void log_line(const std::string& line, RingPass& pending);

    std::map<int, std::vector<std::uint8_t>> frames_;
    std::map<int, RingPass> passes_;
    std::set<int> steps_, opens_;
    std::vector<std::uint8_t> wram_;
    int wram_frame_ = -1;
};

// Ordner der Läufe: EVERMORE_RING_RUNS, sonst <rom-ordner>/../ring, sonst assets/dumps/ring im Nachbarrepo.
re::fs::path ring_runs_dir(const std::string& rom_dir);

}  // namespace test
}  // namespace evermore

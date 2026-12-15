#pragma once
// Gemeinsame Hilfen der Testfälle: ROM laden, Dateien lesen, Abzugsordner finden und fehlende Abzüge als übersprungen
// melden (skip(), check.h).
//
// Zeichensatz: main bekommt rom_dir als char** im ANSI-Zeichensatz des Systems (evermore_test hat kein UTF-8-Manifest),
// und genauso lesen GetFileAttributesA, fopen und die Umgebungsvariablen. Deshalb gehen alle Pfade hier über
// std::filesystem::path, das schmale Zeichenketten ebenfalls im ANSI-Zeichensatz nach UTF-16 umwandelt; nie Byte für
// Byte (std::wstring(s.begin(), s.end()) zerlegt Umlaute).
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <functional>

#include "platform/window.h"
#include "scene/sound_command.h"

namespace evermore::test {

// Ziel für KeyScript::send: die Tasten gehen als Nachricht an das (unsichtbare) Fenster.
inline std::function<void(int, bool)> post_to(Window& window) {
    return [&window](int vk, bool down) { window.post_key(vk, down); };
}

// Eingaben und Bildnummern, eine Regel für alle Tests: Ein Szenenschritt ab Bild F (Scene::step, Flow::step,
// BootScene::step) verarbeitet die Tasten, die das Spiel in der Austastlücke nach Bild F liest; danach zeigt die
// Szene Bild F + 1.
// - Mesen-Läufe der Szenen (title_dump.lua, text_name_dump.py, SOE_INPUT "F:taste"): setInput beim Abfragen in der
//   Austastlücke nach Bild F, also Schritt F.
// - Slice-Orakel (slice_oracle.lua): trace.csv nennt in Zeile F die Tasten, die am Ende von Bild F - 1 gesetzt und
//   gleich danach gelesen wurden, also Schritt F - 1. Belegt an der Spalte pad ($0EC8, vom NMI danach geschrieben,
//   abgelegt vor dem NMI von Bild F): START steht dort schon in Zeile 2153, und mit Schritt 2152 blendet der Titel im
//   Ablauf Bild für Bild wie in Spalte inidisp aus (2157 bis 2170, tests/test_e2e.cpp).
inline constexpr int kTraceInputLead = 1;
// START im Titel, zwei Bilder gehalten. Die Szenenläufe (name/, title/, save/) haben ihn in Schritt 2153 (die Zahlen
// aus trace.csv als SOE_INPUT eingespielt), das Slice-Orakel ein Bild früher.
inline constexpr int kSceneRunStartStep = 2153;
inline constexpr int kSliceStartStep = 2153 - kTraceInputLead;
inline constexpr int kStartHeldSteps = 2;

// Dateiname der unterstützten ROM im ROM-Ordner.
inline constexpr char kEuropeRomName[] = "Secret of Evermore (Europe).sfc";

// <rom_dir>/<name> als Pfad.
std::filesystem::path rom_file(const std::string& rom_dir, const std::string& name = kEuropeRomName);

// Kopflose Bytes der Europa-ROM (engine/rom load_rom); leer, wenn sie fehlt oder nicht die Europa-Fassung ist.
std::vector<std::uint8_t> load_europe_rom(const std::string& rom_dir);

// Ganze Datei; false, wenn sie fehlt oder nicht ganz lesbar ist.
bool read_file(const std::filesystem::path& path, std::vector<std::uint8_t>& out);

// Ordner mit lokalen Abzügen: die Umgebungsvariable env, wenn gesetzt, sonst <rom_dir>/../<sub>.
std::filesystem::path dump_dir(const std::string& rom_dir, const char* env, const std::filesystem::path& sub);

// Durchlauf-Mitschnitt des Vorspanns (secret-of-evermore-re tools/field/intro_trace.py, passes.txt mit Beben sh):
// EVERMORE_INTRO_TRACE, sonst <rom_dir>/../intro/trace2.
std::filesystem::path intro_trace_dir(const std::string& rom_dir);

// true, wenn path existiert. Sonst meldet es den laufenden Fall mit skip() als übersprungen (what und Pfad im Text)
// und gibt false; der Fall kehrt dann zurück: if (!require_dump(p, "PPU-Abzüge")) return;
bool require_dump(const std::filesystem::path& path, const std::string& what);

// Kommandos der SNES-CPU an den Tontreiber aus einem Port-Protokoll (Zeilen "frame=F port=P value=V ..."): je
// Schreibzugriff auf Port 3 eines, mit den zuletzt geschriebenen Ports 0 und 1, für Bilder from bis vor end. Ohne die
// Kommandos, die engine/audio zu einem Lied selbst schickt (Hochladen $0E, $02, Start $06). Leer ohne Datei.
std::vector<SoundCommand> load_port_commands(const std::filesystem::path& path, int from, int end);

// nmi.txt eines Titel-Abzugs (secret-of-evermore-re docs/title.md, "Lost ticks"): je Bild F der NMI davor, Takt t
// ($0B19), ob der Durchlauf da fertig war (finalize, $D9 und $0F3C frei) und wie viele CGRAM-Aufträge er mitnahm.
// Nach Bild geordnet; leer ohne Datei.
struct NmiLine {
    int frame = 0;
    bool done = true;
    std::uint32_t tick = 0;
    int cgram_pending = 0;
};
std::map<int, NmiLine> load_nmi(const std::filesystem::path& path);

// Prüfpunkt des Slice-Orakels, der in einem Liedwechsel liegt: nur mit ops.txt neben passes.txt vergleichbar.
inline constexpr int kSongLoadCheckpoint = 58;

// Bild und Takt je Durchlauf (Mitschnitt des Originals oder Lauf der Engine), um Bilder in Takte umzurechnen: die
// Engine baut verlorene Takte nicht nach (docs/plan.md), verglichen wird darum Takt für Takt. Ein Durchlauf beginnt
// nach dem NMI seines Bildes; was in Bild F geschieht oder zu sehen ist, gehört zum letzten Durchlauf, der bis F
// begonnen hat, frames_after Bilder nach seinem Beginn (Wartestellen im Durchlauf oder verlorene Takte danach).
class PassClock {
public:
    void add(int frame, std::uint32_t tick) { passes_.push_back({frame, tick}); }  // in Laufreihenfolge
    // Uhr aus nmi.txt: Bild F zeigt den Stand von Takt t.
    static PassClock from_nmi(const std::map<int, NmiLine>& nmi) {
        PassClock c;
        for (const auto& [f, line] : nmi) c.add(f, line.tick);
        return c;
    }
    // Uhr aus einem Durchlauf-Mitschnitt (Zeilen "Bild Takt-hex ...", z. B. intro/trace2/passes.txt); leer ohne Datei.
    // Liegt ops.txt daneben (Zeilen "Bild Takt-hex Adresse Befehl Slot"), kennt die Uhr auch die Liedwechsel.
    static PassClock from_passes(const std::filesystem::path& path);
    // Befehl MUSIC in Bild frame des Takts tick: während $8CDABF das Lied hochlädt, ist der NMI aus ($8CDAD7
    // STZ $4200), das Bild bleibt auf dem Stand dieses Bilds. resume: Bild des nächsten Befehls desselben Takts, ab da
    // läuft der Durchlauf weiter (ohne einen: bis zum nächsten Durchlauf). Die Engine baut die Ladezeit nicht nach
    // (docs/plan.md); at() zählt darum die Ladebilder nicht mit.
    void add_song_load(std::uint32_t tick, int frame, int resume = std::numeric_limits<int>::max()) {
        song_loads_[tick] = {frame, resume};
    }
    bool knows_song_loads() const { return !song_loads_.empty(); }
    bool empty() const { return passes_.empty(); }
    std::uint32_t first_tick() const { return passes_.empty() ? 0 : passes_.front().tick; }
    int last_frame() const { return passes_.empty() ? 0 : passes_.back().frame; }
    struct At {
        std::uint32_t tick = 0;
        int frames_after = 0;
    };
    // false, wenn bis frame noch kein Durchlauf begonnen hat.
    bool at(int frame, At& out) const {
        const auto it =
            std::upper_bound(passes_.begin(), passes_.end(), frame, [](int f, const Pass& p) { return f < p.frame; });
        if (it == passes_.begin()) return false;
        out = {std::prev(it)->tick, frame - std::prev(it)->frame};
        if (const auto load = song_loads_.find(out.tick); load != song_loads_.end() && frame > load->second.frame)
            out.frames_after -= std::min(frame, load->second.resume) - load->second.frame;
        return true;
    }
    // Bild, in dem der Durchlauf mit dem Zählerstand tick begonnen hat. Der Zähler wächst je Durchlauf um eins; vor dem
    // ersten und nach dem letzten Eintrag gilt, dass jedes Bild einen Durchlauf bringt (keine verlorenen Takte).
    // Ohne Einträge (Mitschnitt fehlt) gibt es keine Antwort.
    std::optional<int> frame_of(std::uint32_t tick) const {
        if (passes_.empty()) return std::nullopt;
        const Pass& first = passes_.front();
        const Pass& last = passes_.back();
        if (tick <= first.tick) return first.frame - static_cast<int>(first.tick - tick);
        if (tick >= last.tick) return last.frame + static_cast<int>(tick - last.tick);
        const auto it = std::lower_bound(passes_.begin(), passes_.end(), tick,
                                         [](const Pass& p, std::uint32_t t) { return p.tick < t; });
        return it->frame;
    }
    // Bilder, die das Original bis Bild frame mehr gebraucht hat als Takte (Bild - Takt, ab dem ersten Eintrag):
    // verlorene Takte und Wartestellen. 0 vor dem ersten und nach dem letzten Eintrag.
    int lost(int frame) const {
        At a;
        if (!at(frame, a) || frame > passes_.back().frame) return 0;
        return (frame - passes_.front().frame) - static_cast<int>(a.tick - passes_.front().tick);
    }

private:
    struct Pass {
        int frame;
        std::uint32_t tick;
    };
    std::vector<Pass> passes_;
    struct SongLoad {
        int frame, resume;
    };
    std::map<std::uint32_t, SongLoad> song_loads_;  // Takt -> MUSIC-Befehl und Ende des Ladens
};

}  // namespace evermore::test

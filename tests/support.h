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
#include <string>
#include <vector>

#include "scene/sound_command.h"

namespace evermore::test {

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

// true, wenn path existiert. Sonst meldet es den laufenden Fall mit skip() als übersprungen (what und Pfad im Text)
// und gibt false; der Fall kehrt dann zurück: if (!require_dump(p, "PPU-Abzüge")) return;
bool require_dump(const std::filesystem::path& path, const std::string& what);

// Kommandos der SNES-CPU an den Tontreiber aus einem Port-Protokoll (Zeilen "frame=F port=P value=V ..."): je
// Schreibzugriff auf Port 3 eines, mit den zuletzt geschriebenen Ports 0 und 1, für Bilder from bis vor end. Ohne die
// Kommandos, die engine/audio zu einem Lied selbst schickt (Hochladen $0E, $02, Start $06). Leer ohne Datei.
std::vector<SoundCommand> load_port_commands(const std::filesystem::path& path, int from, int end);

// Bild und Takt je Durchlauf (Mitschnitt des Originals oder Lauf der Engine), um Bilder in Takte umzurechnen: die
// Engine baut verlorene Takte nicht nach (docs/plan.md), verglichen wird darum Takt für Takt. Ein Durchlauf beginnt
// nach dem NMI seines Bildes; was in Bild F geschieht oder zu sehen ist, gehört zum letzten Durchlauf, der bis F
// begonnen hat, frames_after Bilder nach seinem Beginn (Wartestellen im Durchlauf oder verlorene Takte danach).
class PassClock {
public:
    void add(int frame, std::uint32_t tick) { passes_.push_back({frame, tick}); }  // in Laufreihenfolge
    bool empty() const { return passes_.empty(); }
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
        return true;
    }

private:
    struct Pass {
        int frame;
        std::uint32_t tick;
    };
    std::vector<Pass> passes_;
};

}  // namespace evermore::test

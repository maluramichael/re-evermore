// Ton des Slices in Spielreihenfolge (docs/slice.md) gegen das Original: jedes Lied mit seinen Klängen ab dem
// Einsprung in den Treiber (Nachbau gegen echten Treiber) und die ganze Kette über alle Liedwechsel im Ton der
// Engine (audio/sound) gegen die Abzüge von Mesen2. Abzüge: <rom-ordner>/../apu/slice/ (Slice-Lauf mit den Eingaben
// des Orakels) und apu/attract/ (ohne Eingabe, Lied 37), erzeugt von soe.spc_slice in secret-of-evermore-re.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "audio/song_data.h"
#include "audio/sound.h"
#include "audio_compare.h"
#include "audio_oracle.h"
#include "check.h"

using namespace evermore;
using evermore::test::apu_dir;
using evermore::test::check;
using evermore::test::have_file;
using evermore::test::progress;
using evermore::test::skip;

namespace {

// Ein Einsprung des Treibers im Lauf und die Schreibzugriffe der SNES-CPU bis zum nächsten Sprung in den Lader.
struct Segment {
    int n = 0, frame = 0, song = 0;
    std::uint64_t entry = 0;
    long long end = -1;  // Takt des Sprungs in den Lader, -1: der Lauf endet vorher
    std::vector<test::PortWrite> writes;
    std::vector<int> write_frames;
};

std::string field(const std::string& line, const char* key) {
    const size_t p = line.find(key);
    return p == std::string::npos ? std::string() : line.substr(p + std::strlen(key));
}

// ports.txt von tools/mesen/apu_slice.lua: Zeilen "entry n=..", "upload ..", sonst Port-Schreibzugriffe.
std::vector<Segment> load_segments(const std::string& dir) {
    std::vector<Segment> out;
    std::ifstream f(dir + "ports.txt");
    std::string line;
    Segment* cur = nullptr;
    while (std::getline(f, line)) {
        if (line.rfind("entry ", 0) == 0) {
            Segment& s = out.emplace_back();
            s.n = std::atoi(field(line, "n=").c_str());
            s.frame = std::atoi(field(line, "frame=").c_str());
            s.song = std::atoi(field(line, "song=").c_str());
            s.entry = std::strtoull(field(line, "spccycle=").c_str(), nullptr, 10);
            cur = &s;
        } else if (line.rfind("upload ", 0) == 0) {
            if (cur) cur->end = std::atoll(field(line, "spccycle=").c_str());
            cur = nullptr;
        } else if (cur) {
            if (const auto w = test::parse_port_line(line)) {
                cur->writes.push_back(*w);
                cur->write_frames.push_back(std::atoi(field(line, "frame=").c_str()));
            }
        }
    }
    return out;
}

std::string label_of(const Segment& s) {
    return "Einsprung " + std::to_string(s.n) + " (Bild " + std::to_string(s.frame) + ", Lied " +
           std::to_string(s.song) + ")";
}

// Je Abschnitt ab first der Nachbau gegen den echten Treiber, bis zum Sprung in den Lader (sonst 60 s).
void check_segments(const std::string& dir, int first, int& exact, int& total) {
    char only[16] = {};  // EVERMORE_AUDIO_SEGMENT=<n>: nur diesen Abschnitt (beim Nachbauen)
    const int only_n = GetEnvironmentVariableA("EVERMORE_AUDIO_SEGMENT", only, sizeof(only)) > 0 ? std::atoi(only) : 0;
    char cov_path[MAX_PATH] = {};  // EVERMORE_AUDIO_COVERAGE=<datei>: Befehlsadressen des Originals
    const bool coverage = GetEnvironmentVariableA("EVERMORE_AUDIO_COVERAGE", cov_path, MAX_PATH) > 0;
    std::vector<std::uint32_t> hits(coverage ? 0x10000 : 0, 0);
    test::CompareOptions opt;
    if (coverage) opt.coverage = &hits;
    for (const Segment& s : load_segments(dir)) {
        if (s.n < first || (only_n && s.n != only_n)) continue;
        const test::ApuDump start = test::load_apu_dump(dir + "e" + std::to_string(s.n) + "_");
        if (!start.ok) {
            check(false, "Abzug e" + std::to_string(s.n) + " unvollständig");
            continue;
        }
        const auto from = static_cast<long long>(s.entry);
        const auto n = static_cast<std::size_t>(s.end > from ? (s.end - from) / 64 : 32040 * 60);
        ++total;
        if (test::compare_driver(label_of(s), start, s.writes, n, opt)) ++exact;
    }
    if (FILE* fc = coverage ? std::fopen(cov_path, "wb") : nullptr) {
        for (size_t pc = 0; pc < hits.size(); ++pc)
            if (hits[pc]) std::fprintf(fc, "%04zX %u\n", pc, hits[pc]);
        std::fclose(fc);
    }
}

}  // namespace

// Alle Lieder und Klänge des Slices in Spielreihenfolge: je Einsprung in den Treiber nach einem Hochladen der Nachbau
// gegen den echten Treiber bis zum nächsten Hochladen, mit den Kommandos, die das Spiel im Slice-Lauf schickt.
// Der erste Sprung nach $0700 (Bild 311) führt den 212-Byte-Lader aus, der vor dem Treiber hochgeladen wird; Einsprung
// 2 (Bild 325) startet den Treiber ohne Lieddaten, ESA steht noch auf 0 und das Echo des DSP schreibt in die
// Nullseite: dieser stille Abschnitt ist nicht Takt für Takt nachgebaut, geprüft wird ab Einsprung 3 (Lied 0).
EVERMORE_TEST_DATA(audio_slice_matches_original) {
    const std::string dir = apu_dir(rom_dir) + "slice/";
    if (!have_file(dir + "e3_aram.bin")) return skip("Slice-Abzüge fehlen in " + dir);
    int exact = 0, total = 0;
    check_segments(dir, 3, exact, total);
    progress("audio_slice_segments", exact, total);
}

// Ohne Eingabe läuft das Titelbild aus, danach Lied 37 (Einsprung 5 des Laufs ohne Eingabe; 1 bis 4 wie im Slice).
EVERMORE_TEST_DATA(audio_attract_matches_original) {
    const std::string dir = apu_dir(rom_dir) + "attract/";
    if (!have_file(dir + "e5_aram.bin")) return skip("Abzüge ohne Eingabe fehlen in " + dir);
    int exact = 0, total = 0;
    check_segments(dir, 4, exact, total);
}

namespace {

// Bereiche, die der Treiber beim Einsprung selbst löscht ($109F) oder als Stapel nutzt: dort darf das Ton-RAM beim
// Einsprung abweichen (Reste des Laders).
bool cleared_by_driver(int a) {
    return a < 0x0700 || (a >= 0xFC00 && a < 0xFE00) || a >= 0xFF00;
}

// Zustand der Engine-APU beim Einsprung gegen den Abzug des Originals an derselben Stelle.
void check_entry(audio::Apu& apu, const std::string& dir, const Segment& s) {
    test::ApuDump d = test::load_apu_dump(dir + "e" + std::to_string(s.n) + "_");
    for (int a = 0; a < 0x10000; ++a)
        if (cleared_by_driver(a)) d.aram[static_cast<size_t>(a)] = apu.ram[a];
    // Zähler und Ausgang der Timer bleiben stehen, sobald der Lader die Timer abschaltet (wann, hängt am Hochladen
    // der SNES-CPU); der Treiber setzt beide beim Einschalten der Timer zurück ($0700: $F1 = $87).
    for (int t = 0; t < 3; ++t) {
        const std::string k = "spc.timer" + std::to_string(t) + ".";
        d.state[k + "stage2"] = std::to_string(apu.timer[t].stage2);
        d.state[k + "output"] = std::to_string(apu.timer[t].output);
    }
    const std::vector<std::string> diff = test::diff_apu(apu, d);
    std::string msg = "Ton der Engine beim " + label_of(s) + " gleich dem Original";
    size_t shown = 0;  // Stimmen-Innenzustand zuletzt, er ist meist nur Folge
    for (const std::string& line : diff)
        if (line.find("voices[") == std::string::npos && shown++ < 12) msg += "\n       " + line;
    for (const std::string& line : diff)
        if (line.find("voices[") != std::string::npos && shown++ < 12) msg += "\n       " + line;
    check(diff.empty(), msg);
    char resync[4] = {};
    if (GetEnvironmentVariableA("EVERMORE_AUDIO_RESYNC", resync, sizeof(resync)) > 0) {
        audio::Apu tmp;
        test::load_apu_state(d, tmp);
        apu.dsp.s = tmp.dsp.s;
    }
}

}  // namespace

// Die ganze Kette im Ton der Engine (audio::Sound): Start im Abzug bei Einsprung 3, danach nur noch die Kommandos
// der SNES-CPU zu ihren Zeitpunkten und das Ende jedes Hochladens; die Lieddaten kommen aus der Extraktion. Bei jedem
// weiteren Einsprung muss der Tonchip so dastehen wie im Original (Ton-RAM samt Echopuffer, DSP-Register und
// -Innenzustand, Timer). Zusammen mit audio_slice_matches_original ist damit jeder Liedwechsel, jedes Ausblenden und
// jeder Klang über der Musik bit-gleich. Außerdem: jeder Schreibzugriff von Bild F liegt in [frame_master(F),
// frame_master(F + 1)), der Zeitbasis der Szenen.
EVERMORE_TEST_DATA(audio_sound_chain_matches_original) {
    const std::string dir = apu_dir(rom_dir) + "slice/";
    if (!have_file(dir + "e3_aram.bin")) return skip("Slice-Abzüge fehlen in " + dir);
    const std::vector<Segment> segs = load_segments(dir);
    char from_env[8] = {};  // EVERMORE_AUDIO_CHAIN_FROM=<n>: Kette erst ab Einsprung n (beim Eingrenzen)
    const int first =
        GetEnvironmentVariableA("EVERMORE_AUDIO_CHAIN_FROM", from_env, sizeof(from_env)) > 0 ? std::atoi(from_env) : 3;
    audio::Sound snd(audio::extract_songs(test::load_europe_rom(rom_dir)));
    check(test::load_apu_state(test::load_apu_dump(dir + "e" + std::to_string(first) + "_"), snd.apu()),
          "Abzug e" + std::to_string(first) + " übernommen");
    int frames_ok = 0, frames_all = 0;
    std::size_t next = 0;
    for (const Segment& s : segs) {
        if (s.n < first) continue;
        snd.upload_done(s.entry, s.song);
        for (size_t i = 0; i < s.writes.size(); ++i) {
            snd.write_port(s.writes[i].target, s.writes[i].port, s.writes[i].value);
            // Zeitbasis nur am Lauf ab dem Einschalten (Einsprung bis 8); die fortgesetzten Läufe (Mesen-Spielstand)
            // haben einen anderen Master-Takt.
            if (s.n > 8) continue;
            const double mc = s.writes[i].target / audio::kClockRatio;
            const int f = s.write_frames[i];
            ++frames_all;
            if (mc >= static_cast<double>(audio::frame_master(f)) &&
                mc < static_cast<double>(audio::frame_master(f + 1)))
                ++frames_ok;
        }
    }
    check(frames_ok == frames_all, "Zeitbasis: " + std::to_string(frames_ok) + " von " + std::to_string(frames_all) +
                                       " Schreibzugriffen im Bild ihres Protokolls");
    std::vector<const Segment*> order;
    for (const Segment& s : segs)
        if (s.n >= first) order.push_back(&s);
    snd.on_enter = [&] {
        if (next > 0 && next < order.size()) check_entry(snd.apu(), dir, *order[next]);
        ++next;
    };
    char probe[16] = {};  // EVERMORE_AUDIO_PROBE=<bild>: Zustand beim Abzug f<bild> vergleichen (beim Eingrenzen)
    if (GetEnvironmentVariableA("EVERMORE_AUDIO_PROBE", probe, sizeof(probe)) > 0) {
        const test::ApuDump p = test::load_apu_dump(dir + "f" + probe + "_");
        snd.run_until(static_cast<std::uint64_t>(p.num("spc.cycle")));
        const std::vector<std::string> d = test::diff_apu(snd.apu(), p);
        std::string msg = std::string("Zustand bei Bild ") + probe;
        for (size_t i = 0; i < d.size() && i < 16; ++i) msg += "\n       " + d[i];
        check(d.empty(), msg);
    }
    if (!order.empty() && order.back()->end > 0)
        snd.run_until(static_cast<std::uint64_t>(order.back()->end));
    else if (!order.empty())
        snd.run_until(order.back()->entry + 64ull * 32040 * 10);
    check(snd.unsupported_pc() == 0, "kein nicht nachgebauter Pfad");
    check(next == order.size(),
          "alle " + std::to_string(order.size()) + " Einsprünge erreicht (" + std::to_string(next) + ")");
}

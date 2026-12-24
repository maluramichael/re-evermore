// Ton des Slices in Spielreihenfolge (docs/slice.md) gegen das Original: jedes Lied mit seinen Klängen ab dem
// Einsprung in den Treiber (Nachbau gegen echten Treiber) und die ganze Kette über alle Liedwechsel im Ton der
// Engine (audio/sound) gegen die Abzüge von Mesen2. Abzüge: <rom-ordner>/../apu/slice/ (Slice-Lauf mit den Eingaben
// des Orakels) und apu/attract/ (ohne Eingabe, Lied 37), erzeugt von soe.spc_slice in secret-of-evermore-re.
#include "os_compat.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include "core/format.h"

#include "audio/song_data.h"
#include "audio/sound.h"
#include "audio/title_sound.h"
#include "audio_compare.h"
#include "audio_oracle.h"
#include "check.h"
#include "game/game_audio.h"
#include "game/menu_stages.h"
#include "support.h"

using namespace evermore;
using evermore::test::apu_dir;
using evermore::test::check;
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
            out.emplace_back();
            Segment& s = out.back();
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

// Je Abschnitt ab first der Nachbau gegen den echten Treiber, bis zum Sprung in den Lader (sonst 60 s). Fehlt das
// Protokoll, ist der Fall übersprungen; sonst müssen es mindestens expected Abschnitte sein.
void check_segments(const std::string& dir, int first, int expected, int& exact, int& total) {
    if (!test::require_dump(dir + "ports.txt", "Port-Protokoll")) return;
    const std::vector<Segment> segs = load_segments(dir);
    char only[16] = {};  // EVERMORE_AUDIO_SEGMENT=<n>: nur diesen Abschnitt (beim Nachbauen)
    const int only_n = GetEnvironmentVariableA("EVERMORE_AUDIO_SEGMENT", only, sizeof(only)) > 0 ? std::atoi(only) : 0;
    char cov_path[MAX_PATH] = {};  // EVERMORE_AUDIO_COVERAGE=<datei>: Befehlsadressen des Originals
    const bool coverage = GetEnvironmentVariableA("EVERMORE_AUDIO_COVERAGE", cov_path, MAX_PATH) > 0;
    std::vector<std::uint32_t> hits(coverage ? 0x10000 : 0, 0);
    test::CompareOptions opt;
    if (coverage) opt.coverage = &hits;
    for (const Segment& s : segs) {
        if (only_n ? s.n != only_n : s.n < first) continue;
        const test::ApuDump start = test::load_apu_dump(dir + "e" + std::to_string(s.n) + "_");
        if (!start.ok) return skip("Abzug e" + std::to_string(s.n) + " fehlt oder ist unvollständig in " + dir);
        const auto from = static_cast<long long>(s.entry);
        const auto n = static_cast<std::size_t>(s.end > from ? (s.end - from) / 64 : 32040 * 60);
        ++total;
        if (test::compare_driver(label_of(s), start, s.writes, n, opt)) ++exact;
    }
    if (!only_n)
        check(total >= expected,
              std::to_string(total) + " von mindestens " + std::to_string(expected) + " Abschnitten im Protokoll");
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
// Nullseite: Tabellenzeiger $00/$01 ändern sich unter dem Treiber, der dann über [$00]+Y E/A-Register liest (im
// Nachbau auf dem Bustakt des Originals). Geprüft wird ab Einsprung 2.
EVERMORE_TEST_DATA(audio_slice_matches_original) {
    const std::string dir = apu_dir(rom_dir) + "slice/";
    if (!test::require_dump(dir + "e2_aram.bin", "Slice-Abzug (soe.spc_slice)")) return;
    int exact = 0, total = 0;
    check_segments(dir, 2, 18, exact, total);
    char only[4] = {};  // mit EVERMORE_AUDIO_SEGMENT nur ein Teil: keine Fortschrittszahl
    if (GetEnvironmentVariableA("EVERMORE_AUDIO_SEGMENT", only, sizeof(only)) == 0)
        progress("audio_slice_segments", exact, total);
}

// Ohne Eingabe läuft das Titelbild aus, danach Lied 37 (Einsprung 5 des Laufs ohne Eingabe; 1 bis 3 wie im Slice,
// in Einsprung 4 läuft das Titelbild länger und blendet aus).
EVERMORE_TEST_DATA(audio_attract_matches_original) {
    const std::string dir = apu_dir(rom_dir) + "attract/";
    if (!test::require_dump(dir + "e5_aram.bin", "Abzug ohne Eingabe (soe.spc_slice --attract)")) return;
    int exact = 0, total = 0;
    check_segments(dir, 4, 2, exact, total);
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
    if (!d.ok) return skip("Abzug e" + std::to_string(s.n) + " fehlt oder ist unvollständig in " + dir);
    for (int a = 0; a < 0x10000; ++a)
        if (cleared_by_driver(a)) d.aram[static_cast<size_t>(a)] = apu.ram[a];
    // Zähler und Ausgang der Timer bleiben stehen, sobald der Lader die Timer abschaltet (wann, hängt am Hochladen
    // der SNES-CPU); der Treiber setzt beide beim Einschalten der Timer zurück ($0700: $F1 = $87).
    for (int t = 0; t < 3; ++t) {
        const std::string k = "spc.timer" + std::to_string(t) + ".";
        d.state[k + "stage2"] = std::to_string(apu.timer[t].stage2);
        d.state[k + "output"] = std::to_string(apu.timer[t].output);
    }
    // Während des Hochladens dekodiert der DSP die ausgeklungenen Stimmen weiter aus dem Ton-RAM, das die SNES-CPU
    // Byte für Byte überschreibt; die Engine schreibt die Lieddaten am Ende auf einmal. Puffer, BRR-Stand und ENDX
    // der stillen Stimmen weichen deshalb ab; ob sie die Ausgabe erreichen, prüft check_chain_pcm. Nach dem
    // Einschalten zeigt Mesen2 FLG = 0, die Engine wie ares $E0 (Reset, stumm, Echo-Schreiben aus); die Ausgabe ab
    // Einsprung 2 ist trotzdem bit-gleich (audio_title_sound_matches_original).
    const auto upload_only = [](const std::string& line) {
        for (const char* k :
             {"voices[", "brrHeader", "brrData", "voiceEndBuffer", "dsp[124]", "dsp[108]: ist 224, Mesen 0"})
            if (line.find(k) != std::string::npos) return true;
        return false;
    };
    std::string msg = "Ton der Engine beim " + label_of(s) + " gleich dem Original (ohne Stimmen-Innenzustand)";
    bool same = true;
    for (const std::string& line : test::diff_apu(apu, d))
        if (!upload_only(line)) {
            same = false;
            msg += "\n       " + line;
        }
    check(same, msg);
}

}  // namespace

namespace {

// Ausgabe der Kette je Abschnitt gegen das Original (Referenz-APU ab dem Abzug des Einsprungs, gleiche Kommandos):
// bit-gleich bis zum nächsten Hochladen.
void check_chain_pcm(const std::string& dir, const std::vector<const Segment*>& order,
                     const std::vector<std::size_t>& entry_sample, const std::vector<std::int16_t>& ours) {
    for (size_t i = 0; i < order.size() && i < entry_sample.size(); ++i) {
        const Segment& s = *order[i];
        // bis zum nächsten Hochladen, beim letzten Lied 60 s (wie check_segments)
        const auto from_cycle = static_cast<long long>(s.entry);
        const auto n = static_cast<std::size_t>(s.end > from_cycle ? (s.end - from_cycle) / 64 : 32040 * 60);
        test::ApuOracle o;
        o.load(test::load_apu_dump(dir + "e" + std::to_string(s.n) + "_"));
        o.set_port_log(s.writes);
        o.run_samples(n);
        const size_t from = entry_sample[i];
        const size_t len = std::min({n * 2, o.apu.samples.size(), ours.size() - std::min(ours.size(), from)});
        size_t first = len;
        for (size_t k = 0; k < len; ++k)
            if (ours[from + k] != o.apu.samples[k]) {
                first = k;
                break;
            }
        check(len == n * 2 && first == len,
              "Ausgabe der Engine im " + label_of(s) + " bit-gleich (" + std::to_string(len / 2) + " Samples" +
                  (first < len ? ", erster Unterschied bei Sample " + std::to_string(first / 2) : "") + ")");
    }
}

}  // namespace

// Die ganze Kette im Ton der Engine (audio::Sound): Start im Abzug bei Einsprung 3, danach nur noch die Kommandos
// der SNES-CPU zu ihren Zeitpunkten und das Ende jedes Hochladens; die Lieddaten kommen aus der Extraktion. Bei jedem
// weiteren Einsprung muss der Tonchip so dastehen wie im Original (Ton-RAM samt Echopuffer, DSP-Register und
// -Innenzustand, Timer). Zusammen mit audio_slice_matches_original ist damit jeder Liedwechsel, jedes Ausblenden und
// jeder Klang über der Musik bit-gleich. Außerdem die Zeitbasis der Szenen: bis Einsprung 8 liegt jeder
// Schreibzugriff von Bild F in [frame_master(F), frame_master(F + 1)). Ab Bild 12650 (Labor) liegen 181 der 6004
// Zugriffe, alle in Einsprung 9 bis 19, bis zu 0,094 Bilder davor (Zeile 196 bis 224) und tragen schon die Nummer des
// nächsten Bildes; Zugriffe direkt nach dem Bildrücklauf bleiben bei Zeile 225,0 bis 225,5, die Basis driftet also
// nicht. Vermutlich Hauptschleife in Lag-Bildern (nicht geprüft). Kommandotabellen späterer Szenen brauchen deshalb
// einen vorzeichenbehafteten Versatz oder das Bild aus dem Master-Takt.
EVERMORE_TEST_DATA(audio_sound_chain_matches_original) {
    const std::string dir = apu_dir(rom_dir) + "slice/";
    if (!test::require_dump(dir + "e3_aram.bin", "Slice-Abzug (soe.spc_slice)")) return;
    if (!test::require_dump(dir + "ports.txt", "Port-Protokoll")) return;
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
            if (s.n > 8) continue;  // siehe oben
            const double mc = s.writes[i].target / audio::kClockRatio;
            const int f = s.write_frames[i];
            ++frames_all;
            if (mc >= static_cast<double>(audio::frame_master(f)) &&
                mc < static_cast<double>(audio::frame_master(f + 1)))
                ++frames_ok;
        }
    }
    check(frames_ok == frames_all, "Zeitbasis: " + std::to_string(frames_ok) + " von " + std::to_string(frames_all) +
                                       " Schreibzugriffen bis Einsprung 8 im Bild ihres Protokolls");
    std::vector<const Segment*> order;
    for (const Segment& s : segs)
        if (s.n >= first) order.push_back(&s);
    if (order.empty()) return skip("Port-Protokoll ohne Einsprung " + std::to_string(first) + " in " + dir);
    if (first == 3) check(order.size() >= 17, "Einsprung 3 bis 19 im Protokoll (" + std::to_string(order.size()) + ")");
    std::vector<std::size_t> entry_sample;  // Index in snd.apu().samples bei jedem Einsprung
    snd.on_enter = [&] {
        if (next > 0 && next < order.size()) check_entry(snd.apu(), dir, *order[next]);
        entry_sample.push_back(snd.apu().samples.size());
        ++next;
    };
    if (order.back()->end > 0)
        snd.run_until(static_cast<std::uint64_t>(order.back()->end));
    else
        snd.run_until(order.back()->entry + 64ull * 32040 * 61);
    check(snd.unsupported_pc() == 0, "kein nicht nachgebauter Pfad");
    check(next == order.size(),
          "alle " + std::to_string(order.size()) + " Einsprünge erreicht (" + std::to_string(next) + ")");
    check_chain_pcm(dir, order, entry_sample, snd.apu().samples);
}

// evermore.exe vom Einschalten an: Ton der Engine ohne jeden Abzug (Tonchip im Zustand nach dem Einschalten, nur
// extrahierte Daten), gesteuert nur von send_title_sound (wie evermore.exe). Bei jedem Einsprung gleich dem Original,
// die Ausgabe jedes Abschnitts bit-gleich, bei Lied 37 über 60 s.
EVERMORE_TEST_DATA(audio_title_sound_matches_original) {
    const std::string dir = apu_dir(rom_dir) + "attract/";
    if (!test::require_dump(dir + "e5_aram.bin", "Abzug ohne Eingabe (soe.spc_slice --attract)")) return;
    audio::Sound snd(audio::extract_songs(test::load_europe_rom(rom_dir)));
    audio::send_title_sound(snd);
    std::vector<const Segment*> order;
    const std::vector<Segment> segs = load_segments(dir);
    for (const Segment& s : segs)
        if (s.n >= 2) order.push_back(&s);
    if (order.size() != 4) return skip("Port-Protokoll ohne Einsprung 2 bis 5 in " + dir);
    const Segment& last = *order.back();  // Lied 37
    std::vector<std::size_t> entry_sample;
    snd.on_enter = [&] {
        const size_t i = entry_sample.size();
        if (i < order.size()) check_entry(snd.apu(), dir, *order[i]);
        entry_sample.push_back(snd.apu().samples.size());
    };
    snd.run_until(last.end > 0 ? static_cast<std::uint64_t>(last.end) : last.entry + 64ull * 32040 * 61);
    check(snd.unsupported_pc() == 0, "kein nicht nachgebauter Pfad");
    check(entry_sample.size() == order.size(), "alle Einsprünge erreicht");
    check_chain_pcm(dir, order, entry_sample, snd.apu().samples);
}

namespace {

// target des Port-0-Zugriffs zum ersten (last = false) bzw. letzten Kommando cmd im Abschnitt, -1 wenn keins; p0
// bekommt den Wert auf Port 0.
double command_target(const Segment& s, std::uint8_t cmd, bool last, int* p0 = nullptr) {
    double found = -1;
    double port0 = -1;
    int value0 = -1;
    for (const test::PortWrite& w : s.writes) {
        if (w.port == 0) {
            port0 = w.target;
            value0 = w.value;
        }
        if (w.port == 3 && w.value == cmd) {
            found = port0;
            if (p0) *p0 = value0;
            if (!last) break;
        }
    }
    return found;
}

}  // namespace

// play_song plant ohne genaue Zeiten aus der Spiellogik: Hochladen geschätzt (upload_master), Kommando $02
// kCommand02Delay nach dem Einsprung. Beides gegen jeden Liedwechsel des Slice-Laufs, dazu der Ablauf selbst.
EVERMORE_TEST_DATA(audio_play_song_estimate) {
    const std::string dir = apu_dir(rom_dir) + "slice/";
    if (!test::require_dump(dir + "ports.txt", "Port-Protokoll")) return;
    const std::vector<Segment> segs = load_segments(dir);
    if (segs.size() < 4) return skip("Port-Protokoll ohne Liedwechsel in " + dir);
    audio::Sound snd(audio::extract_songs(test::load_europe_rom(rom_dir)));
    const double frame = static_cast<double>(audio::kMasterPerFrame) * audio::kClockRatio;
    double worst_upload = 0, worst_02 = 0, worst_06 = 0;
    int uploads = 0, start_param_ok = 0;
    for (size_t i = 1; i < segs.size(); ++i) {
        const Segment& s = segs[i];
        if (s.n < 4) continue;  // ab Lied 1; Treiber und Lied 0 lädt das Spiel beim Einschalten
        const double cmd0e = command_target(segs[i - 1], 0x0E, true);
        const double cmd02 = command_target(s, 0x02, false);
        if (cmd0e < 0 || cmd02 < 0) continue;
        const double estimate = cmd0e + static_cast<double>(snd.upload_master(s.song)) * audio::kClockRatio;
        worst_upload = std::max(worst_upload, std::abs(estimate - static_cast<double>(s.entry)) / frame);
        worst_02 = std::max(
            worst_02, std::abs(cmd02 - static_cast<double>(s.entry) - static_cast<double>(audio::kCommand02Delay)));
        int p06 = -1;
        const double cmd06 = command_target(s, 0x06, false, &p06);
        if (p06 == s.song - 1) ++start_param_ok;
        worst_06 = std::max(
            worst_06, std::abs((cmd06 - cmd02) / audio::kClockRatio - static_cast<double>(audio::kCommand06Delay)));
        ++uploads;
    }
    check(uploads >= 16, std::to_string(uploads) + " Liedwechsel mit $0E und $02 im Protokoll");
    check(worst_upload <= 0.35,
          "geschätztes Hochladen höchstens 0,35 Bilder daneben (" + std::to_string(worst_upload) + ")");
    check(worst_02 <= 512, "Kommando $02 kCommand02Delay nach dem Einsprung, höchstens 8 Samples daneben (" +
                               std::to_string(worst_02) + " halbe Takte)");
    check(start_param_ok == uploads, "Kommando $06 mit Lied - 1 bei jedem Liedwechsel (" +
                                         std::to_string(start_param_ok) + " von " + std::to_string(uploads) + ")");
    check(worst_06 <= 1400, "Kommando $06 kCommand06Delay nach $02, höchstens 1400 Master-Takte daneben (" +
                                std::to_string(worst_06) + ")");

    // Ablauf: ohne Treiber nichts geplant; mit Treiber $0E, Einsprung zur Schätzung, $02 angenommen.
    check(!snd.play_song(audio::frame_master(400), 0), "play_song ohne geladenen Treiber abgelehnt");
    snd.upload_done(segs[1].entry, -1);  // Treiber wie beim Einschalten (Einsprung 2)
    const std::uint64_t mc = audio::frame_master(326);
    check(snd.play_song(mc, 0), "play_song mit geladenem Treiber");
    std::vector<std::uint64_t> entries;
    snd.on_enter = [&] { entries.push_back(snd.apu().cycle); };
    const auto expected =
        static_cast<std::uint64_t>(static_cast<double>(mc + snd.upload_master(0)) * audio::kClockRatio);
    snd.run_until(expected + 2 * static_cast<std::uint64_t>(frame));
    check(entries.size() == 2 && entries[1] >= expected && entries[1] < expected + 64,
          "Einsprung von Lied 0 zur geschätzten Zeit");
    check(snd.apu().ram[0xED] == 2, "Kommando $02 nach dem Hochladen angenommen (Zähler 2 in $ED)");
    check(snd.unsupported_pc() == 0, "kein nicht nachgebauter Pfad");
}

// Ton des Ablaufs (game::GameAudio) wie im Spiel mit -hz 50: Einschalten bis Bild 379 aus dem Titelskript, danach die
// Befehle der Titelszene (hier aus dem Port-Mitschnitt mit START in Bild 2153, gleich denen der Szene laut
// tests/test_title.cpp, title_sound_commands_match_ports) und die Liedwünsche der Szenen (Titel ab 422,
// Namenseingabe ab 2187). Je Logikbild ein Schritt, dessen Samples der Test aus dem Puffer holt wie die Ausgabe.
//  1. Bis Bild 2187 bit-gleich zu einer Referenz, die dieselben Befehle und Lied 1 mit Sound::play_song_at bekommt:
//     GameAudio reicht alles unverändert und in der Reihenfolge des Spiels weiter (ohne Toleranz, beide Seiten
//     schätzen das Hochladen gleich).
//  2. Gegen das gemessene Titelskript weicht davon nur die geschätzte Hochladezeit ab: Einsprung von Lied 1 höchstens
//     kUploadEstimateTolerance daneben (sound.h: lineare Näherung über die 16 Liedwechsel, bis 0,34 Bilder).
EVERMORE_TEST_DATA(audio_game_audio_follows_scenes) {
    constexpr int kTitleSong = 1, kTitleSongFrame = 422, kNameSongFrame = 2187;  // Lieder wie in test_game.cpp
    constexpr double kUploadEstimateTolerance = 0.34;                            // Bilder
    const std::vector<std::uint8_t> rom = test::load_europe_rom(rom_dir);
    const auto ports = test::load_port_commands(rom_dir + "/../apu/slice/ports.txt", 380, kNameSongFrame);
    if (ports.empty()) return skip("kein Port-Mitschnitt unter " + rom_dir + "/../apu/slice");
    game::GameAudio ga(rom, false, game::kPalLogicHz);  // neu gebaut: frisch eingeschaltet
    audio::Sound& snd = *ga.sound();
    std::vector<std::uint64_t> entries;
    snd.on_enter = [&] { entries.push_back(snd.apu().cycle); };
    audio::Sound ref(audio::extract_songs(rom));
    audio::send_title_frames(ref, 0, 379);
    ga.song(0);
    std::vector<std::int16_t> a, step;
    std::size_t k = 0;
    for (int f = 2; f <= 2400; ++f) {  // Bild 1 ist das Einschalten, jeder Schritt führt ins nächste
        // Reihenfolge wie Game::run_steps: erst die Befehle des Schritts, dann das Lied, dann der Schritt.
        for (; k < ports.size() && ports[k].frame == f; ++k) {
            ga.command(ports[k]);
            ref.send(f, ports[k].cmd, ports[k].p0, ports[k].p1);
        }
        if (f == kTitleSongFrame) {
            ga.song(kTitleSong);
            ref.play_song_at(f, kTitleSong);
        }
        if (f == kNameSongFrame) ga.song(game::kNameSong);
        ga.step(false);
        step.resize(ga.samples().size() * 2);
        ga.samples().pull(step.data(), step.size() / 2);
        a.insert(a.end(), step.begin(), step.end());
    }
    const auto change = audio::apu_cycle(audio::frame_master(kNameSongFrame));
    ref.run_until(change);
    const auto n = static_cast<std::ptrdiff_t>(change / 64 * 2);
    const std::vector<std::int16_t>& b = ref.apu().samples;
    const bool long_enough = static_cast<std::ptrdiff_t>(a.size()) >= n && static_cast<std::ptrdiff_t>(b.size()) >= n;
    const auto first = long_enough ? std::mismatch(a.begin(), a.begin() + n, b.begin()).first - a.begin() : 0;
    check(long_enough && first == n,
          "bis Bild 2187 bit-gleich zur Referenz mit denselben Befehlen (" + std::to_string(n / 2) + " Samples" +
              (first < n ? ", erster Unterschied bei " + std::to_string(first / 2) : std::string()) + ")");
    audio::Sound title(audio::extract_songs(rom));
    std::vector<std::uint64_t> measured;
    title.on_enter = [&] { measured.push_back(title.apu().cycle); };
    audio::send_title_sound(title);
    title.run_until(change);
    const double cycles_per_frame = static_cast<double>(audio::kMasterPerFrame) * audio::kClockRatio;
    const double off = entries.size() >= 3 && measured.size() >= 3
                           ? (static_cast<double>(entries[2]) - static_cast<double>(measured[2])) / cycles_per_frame
                           : 99.0;
    check(std::abs(off) <= kUploadEstimateTolerance,
          evermore::format("Einsprung von Lied 1 {:+.3f} Bilder neben dem gemessenen (Toleranz {:.2f})", off,
                           kUploadEstimateTolerance));
    // Die Schritte bis Bild 2400 reichen über das Hochladen von Lied 22 (gut 75 Bilder).
    check(entries.size() == 4, "Treiber, Lied 0, 1 und 22 geladen (" + std::to_string(entries.size()) + " Einsprünge)");
    check(snd.apu().ram[0xED] == 3, "Kommandos $02 und $06 nach dem Hochladen angenommen (Zähler 3 in $ED)");
    check(snd.unsupported_pc() == 0, "kein nicht nachgebauter Pfad");
}

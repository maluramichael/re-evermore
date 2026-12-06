// Ton: S-DSP (third_party/snes_dsp), Referenz-APU (audio_oracle) und später Sequenzer und Extraktion
// (engine/audio). Die Fälle mit Spieldaten brauchen neben der ROM die APU-Abzüge aus Mesen2 unter
// <rom-ordner>/../apu (tools/mesen/apu_dump.lua in secret-of-evermore-re, nicht im Repo).
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "audio/apu.h"
#include "audio/audio_out.h"
#include "audio/driver.h"
#include "audio/music.h"
#include "audio/song_data.h"
#include "core/background.h"
#include "rom/rom_check.h"
#include "audio_oracle.h"
#include "check.h"
#include "snes_dsp.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::progress;
using evermore::test::skip;

namespace {

std::string apu_dir(const std::string& rom_dir) { return rom_dir + "/../apu/"; }

bool have_file(const std::string& p) {
    const DWORD a = GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

}  // namespace

// BRR-Dekoder und Hüllkurve des DSP an einem synthetischen Sample: ein Block mit Filter 0, Verschiebung 12,
// Nibble 1 ergibt 0x800 (12 Bit links, dann 1 rechts) und nach dem Abschneiden auf 15 Bit 0x1000 im Puffer.
EVERMORE_TEST(dsp_brr_direct_gain) {
    static std::uint8_t ram[0x10000] = {};
    // DIR auf Seite 2, Quelle 0 zeigt auf 0x1000 (Start und Schleife)
    ram[0x200] = 0x00; ram[0x201] = 0x10; ram[0x202] = 0x00; ram[0x203] = 0x10;
    ram[0x1000] = 0xC3;  // Verschiebung 12, Filter 0, Schleife, Ende
    for (int i = 1; i < 9; ++i) ram[0x1000 + i] = 0x11;
    snes_dsp::Dsp dsp(ram);
    dsp.reset();
    dsp.write(0x6C, 0x20);  // FLG: kein Reset, nicht stumm, Echo-Schreiben aus
    dsp.write(0x5D, 0x02);  // DIR
    dsp.write(0x00, 0x7F);  // VOL L
    dsp.write(0x01, 0x7F);  // VOL R
    dsp.write(0x02, 0x00);
    dsp.write(0x03, 0x10);  // Tonhöhe 0x1000 = 32 kHz
    dsp.write(0x04, 0x00);  // Quelle 0
    dsp.write(0x05, 0x00);  // GAIN-Modus
    dsp.write(0x07, 0x7F);  // direkte Hüllkurve 0x7F0
    dsp.write(0x0C, 0x7F);
    dsp.write(0x1C, 0x7F);
    dsp.write(0x4C, 0x01);  // KON Stimme 0
    std::vector<std::int16_t> out;
    for (int i = 0; i < 32 * 64; ++i) {
        dsp.step();
        if (dsp.sample_ready()) {
            out.push_back(dsp.sample_left());
            dsp.clear_sample();
        }
    }
    check(out.size() == 64, "64 Samples in 64*32 Schritten");
    check(dsp.s.voice[0].buffer[0] == 0x1000, "BRR: Nibble 1 mit Verschiebung 12 ergibt 0x1000 im Puffer");
    check(dsp.s.voice[0].env == 0x7F0, "direkte Hüllkurve 0x7F0");
    // Gleichwert 0x1000 nach Gauß (Summe der vier Gewichte 2048 -> etwa 0x1000), Hüllkurve 0x7F0/0x800,
    // Stimmen- und Hauptlautstärke je 127/128: etwa 0x1000 * 0.99 * 0.99 * 0.99
    const int last = out.back();
    check(last > 0xF00 && last < 0x1000, "stetiger Ausgang nach dem Einschwingen: " + std::to_string(last));
}

namespace {

// Zustand der Referenz-APU (aus einem Mesen-Abzug geladen) in die APU der Engine übernehmen.
void copy_state(const test::ApuOracle& o, audio::Apu& apu) {
    std::copy(o.ram, o.ram + 0x10000, apu.ram);
    apu.dsp.s = o.dsp.s;
    for (int i = 0; i < 3; ++i) {
        apu.timer[i].enabled = o.timer[i].enabled;
        apu.timer[i].timers_enabled = o.timer[i].timers_enabled;
        apu.timer[i].output = o.timer[i].output;
        apu.timer[i].stage0 = o.timer[i].stage0;
        apu.timer[i].stage1 = o.timer[i].stage1;
        apu.timer[i].prev_stage1 = o.timer[i].prev_stage1;
        apu.timer[i].stage2 = o.timer[i].stage2;
        apu.timer[i].target = o.timer[i].target;
    }
    for (int i = 0; i < 4; ++i) {
        apu.cpu_regs[i] = o.cpu_regs[i];
        apu.out_regs[i] = o.out_regs[i];
    }
    apu.ram_regs[0] = o.ram_regs[0];
    apu.ram_regs[1] = o.ram_regs[1];
    apu.dsp_addr = o.dsp_addr;
    apu.rom_enabled = o.rom_enabled;
    apu.write_enabled = o.write_enabled;
    apu.cycle = o.cycle;
    for (const auto& p : o.schedule()) apu.post_cpu_write(p.apply_at, p.port, p.value);
}

struct DspWrite {
    std::uint64_t cycle;
    std::uint8_t reg, value;
    bool operator==(const DspWrite& o) const { return cycle == o.cycle && reg == o.reg && value == o.value; }
};

std::string hex(unsigned v, int w) {
    char b[16];
    std::snprintf(b, sizeof(b), "%0*X", w, v);
    return b;
}

}  // namespace

namespace {

// Nachbau gegen den echten Treiber in der Referenz-APU, beide ab dem Abzug start (Einsprung in den Treiber) und mit
// denselben Kommandos der SNES-CPU: gleiche Ablaufpunkte zum gleichen Takt, gleiche DSP-Schreibzugriffe (Takt,
// Register, Wert) und bit-gleiche 32-kHz-Ausgabe über n Samples. ref bekommt auf Wunsch die Ausgabe des Originals.
// Gibt true zurück, wenn alles gleich ist.
// Abdeckung für den Nachbau: welche Befehlsadressen der echte Treiber ausführt (EVERMORE_AUDIO_COVERAGE=<datei>,
// geschrieben von audio_slice_matches_original).
std::vector<std::uint32_t> g_coverage;

bool compare_driver(const std::string& label, const test::ApuDump& start, std::vector<test::PortWrite> writes,
                    std::size_t n, std::vector<std::int16_t>* ref = nullptr) {
    test::ApuOracle o;
    const bool silent = o.load(start);
    o.set_port_log(std::move(writes));
    audio::Apu apu;
    copy_state(o, apu);
    std::vector<DspWrite> ours, theirs;
    std::vector<std::pair<std::uint16_t, std::uint64_t>> marks;
    std::vector<bool> marked(0x10000, false);
    apu.on_dsp_write = [&](std::uint64_t c, std::uint8_t r, std::uint8_t v) { ours.push_back({c, r, v}); };
    audio::Driver drv(apu);
    drv.on_mark = [&](std::uint16_t pc, std::uint64_t c) {
        marks.emplace_back(pc, c);
        marked[pc] = true;
    };
    drv.enter();
    drv.run_samples(n);
    const bool supported = drv.unsupported_pc() == 0;
    check(supported, label + ": kein nicht nachgebauter Pfad (erster: $" + hex(drv.unsupported_pc(), 4) + ")");

    std::vector<std::pair<std::uint16_t, std::uint64_t>> trace;
    o.on_dsp_write = [&](std::uint64_t c, std::uint8_t r, std::uint8_t v) { theirs.push_back({c, r, v}); };
    o.on_exec = [&](std::uint16_t pc) {
        if (marked[pc]) trace.emplace_back(pc, o.cycle);
        if (!g_coverage.empty()) ++g_coverage[pc];
    };
    char dbg[64] = {};
    if (GetEnvironmentVariableA("EVERMORE_AUDIO_DEBUG", dbg, sizeof(dbg)) > 0) {
        const unsigned long long from = std::strtoull(dbg, nullptr, 10), to = from + 400;
        o.on_access = [&](char k, std::uint16_t a) {
            if (o.cycle >= from && o.cycle < to)
                std::printf("DBG %llu pc=%04X %c %04X\n", static_cast<unsigned long long>(o.cycle), o.pc(), k, a);
        };
    }
    o.run_samples(n);
    if (ref) *ref = o.samples;

    // Beide Läufe enden nicht auf demselben Takt (der Nachbau läuft ganze Schleifendurchgänge): nur bis zum
    // früheren Ende vergleichen.
    const std::uint64_t end = std::min(apu.cycle, o.cycle);
    auto cut_marks = [end](std::vector<std::pair<std::uint16_t, std::uint64_t>>& v) {
        while (!v.empty() && v.back().second >= end) v.pop_back();
    };
    auto cut_writes = [end](std::vector<DspWrite>& v) {
        while (!v.empty() && v.back().cycle >= end) v.pop_back();
    };
    cut_marks(marks);
    cut_marks(trace);
    cut_writes(ours);
    cut_writes(theirs);

    size_t m = std::min(marks.size(), trace.size()), i = 0;
    while (i < m && marks[i] == trace[i]) ++i;
    std::string where;
    if (i < m || marks.size() != trace.size()) {
        where = " erster Unterschied bei Nr. " + std::to_string(i);
        for (size_t k = i >= 12 ? i - 12 : 0; k < i + 3 && k < std::max(marks.size(), trace.size()); ++k) {
            where += "\n       Nachbau " +
                     (k < marks.size() ? "$" + hex(marks[k].first, 4) + " @" + std::to_string(marks[k].second) : "-") +
                     "   Original " +
                     (k < trace.size() ? "$" + hex(trace[k].first, 4) + " @" + std::to_string(trace[k].second) : "-");
        }
    }
    check(where.empty(), label + ": Ablaufpunkte gleich (" + std::to_string(marks.size()) + ")" + where);

    m = std::min(ours.size(), theirs.size());
    i = 0;
    while (i < m && ours[i] == theirs[i]) ++i;
    std::string dw;
    if (i < m || ours.size() != theirs.size()) {
        dw = " erster Unterschied bei Nr. " + std::to_string(i);
        for (size_t k = i >= 2 ? i - 2 : 0; k < i + 3 && k < std::max(ours.size(), theirs.size()); ++k) {
            auto f = [](const std::vector<DspWrite>& v, size_t j) {
                return j < v.size() ? "$" + hex(v[j].reg, 2) + "=" + hex(v[j].value, 2) + " @" + std::to_string(v[j].cycle)
                                    : std::string("-");
            };
            dw += "\n       Nachbau " + f(ours, k) + "   Original " + f(theirs, k);
        }
    }
    check(dw.empty(), label + ": DSP-Schreibzugriffe gleich (" + std::to_string(ours.size()) + ")" + dw);

    const size_t len = std::min(apu.samples.size(), o.samples.size());
    size_t first = len;
    for (size_t k = 0; k < len; ++k)
        if (apu.samples[k] != o.samples[k]) {
            first = k;
            break;
        }
    const bool pcm = len >= n * 2 && first == len;
    check(pcm, label + ": PCM bit-gleich über " + std::to_string(len / 2) + " Samples (" +
                   std::to_string(len / 2 / 32040) + " s)" +
                   (first < len ? ", erster Unterschied bei Sample " + std::to_string(first / 2) : "") +
                   (silent ? "" : ", Abzug mit klingender Stimme (Hüllkurvenphase angenommen)"));
    return supported && where.empty() && dw.empty() && pcm;
}

}  // namespace

// Der Nachbau des Soundtreibers (engine/audio/driver) gegen den echten Treiber in der Referenz-APU, beide ab dem
// Abzug beim Einsprung nach dem Hochladen von Lied 1 und mit denselben Kommandos der SNES-CPU (Titelbild samt
// Klang $0A): gleiche Ablaufpunkte, gleiche DSP-Schreibzugriffe und bit-gleiche 32-kHz-Ausgabe über 30 s.
EVERMORE_TEST_DATA(audio_driver_matches_original) {
    const std::string dir = apu_dir(rom_dir);
    if (!have_file(dir + "s1_aram.bin")) return skip("APU-Abzüge fehlen in " + dir);
    std::vector<std::int16_t> ref;
    compare_driver("Lied 1", test::load_apu_dump(dir + "s1_"), test::load_port_log(dir + "s1_ports.txt"), 32040 * 30,
                   &ref);
    // Ausgabe des echten Treibers zum Anhören (EVERMORE_AUDIO_REF_WAV=<datei>, nicht im Repo)
    wchar_t ref_wav[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"EVERMORE_AUDIO_REF_WAV", ref_wav, MAX_PATH) > 0)
        audio::write_wav(ref_wav, ref, audio::kSampleRate);
}

// Die Referenz-APU (LakeSnes-SPC700 + eigener DSP + Timer und Ports wie Mesen2) muss den echten Treiber genauso
// weiterlaufen lassen wie Mesen2: Start im Abzug beim Wiedereintritt in den Treiber nach dem Hochladen von
// Lied 1 (Titel), Kommandos der SNES-CPU aus dem Protokoll, Vergleich mit späteren Abzügen (ARAM samt Echopuffer,
// DSP-Register, DSP-Innenzustand, Timer, SPC700-Register).
EVERMORE_TEST_DATA(audio_oracle_matches_mesen) {
    const std::string dir = apu_dir(rom_dir);
    if (!have_file(dir + "s1_aram.bin")) {
        check(false, "APU-Abzüge fehlen in " + dir + " (tools/mesen/apu_dump.lua, SOE_OUT=<dir>s1_)");
        return;
    }
    const test::ApuDump start = test::load_apu_dump(dir + "s1_");
    check(start.ok, "Abzug s1_ gelesen");
    test::ApuOracle o;
    check(o.load(start), "alle Stimmen im Abzug still (Hüllkurvenphase bekannt)");
    o.set_port_log(test::load_port_log(dir + "s1_ports.txt"));
    // Abdeckung: welche Treiberbefehle in den 30 s laufen (EVERMORE_AUDIO_COVERAGE=<datei>), Hilfe beim Nachbau.
    // Je Befehlsadresse: Anzahl, kürzeste und längste Taktzahl und die Lage der Zugriffe auf $F0-$FF im Befehl.
    std::vector<std::uint32_t> hits(0x10000, 0), cmin(0x10000, 0xFFFF), cmax(0x10000, 0);
    std::vector<std::string> io(0x10000);
    char cov_path[MAX_PATH] = {};
    const bool coverage = GetEnvironmentVariableA("EVERMORE_AUDIO_COVERAGE", cov_path, MAX_PATH) > 0;
    int cur_pc = -1, cur_n = 0;
    std::string cur_io;
    auto finish = [&]() {
        if (cur_pc < 0) return;
        const auto pc = static_cast<size_t>(cur_pc);
        cmin[pc] = std::min<std::uint32_t>(cmin[pc], static_cast<std::uint32_t>(cur_n));
        cmax[pc] = std::max<std::uint32_t>(cmax[pc], static_cast<std::uint32_t>(cur_n));
        if (io[pc].empty()) io[pc] = cur_io;
    };
    if (coverage) {
        o.on_exec = [&](std::uint16_t pc) {
            finish();
            ++hits[pc];
            cur_pc = pc;
            cur_n = 0;
            cur_io.clear();
        };
        o.on_access = [&](char kind, std::uint16_t a) {
            ++cur_n;
            if (kind != 'I' && a >= 0xF0 && a <= 0xFF) {
                char b[16];
                std::snprintf(b, sizeof(b), " %c%02X@%d", kind, a, cur_n);
                cur_io += b;
            }
        };
    }
    for (const char* f : {"520", "1000", "1600", "1640", "1720", "2000"}) {
        const test::ApuDump later = test::load_apu_dump(dir + "s1_f" + f + "_");
        if (!later.ok) {
            check(false, std::string("Abzug f") + f + " fehlt");
            continue;
        }
        o.run_until(static_cast<std::uint64_t>(later.num("spc.cycle")));
        const std::vector<std::string> d = o.diff(later);
        std::string msg = std::string("Referenz-APU gleich Mesen2 bei Bild ") + f;
        for (size_t i = 0; i < d.size() && i < 12; ++i) msg += "\n       " + d[i];
        check(d.empty(), msg);
    }
    if (coverage) {
        FILE* fc = std::fopen(cov_path, "wb");
        if (fc) {
            finish();
            for (size_t pc = 0; pc < 0x10000; ++pc)
                if (hits[pc]) std::fprintf(fc, "%04zX %u %u %u%s\n", pc, hits[pc], cmin[pc], cmax[pc], io[pc].c_str());
            std::fclose(fc);
        }
    }
}

namespace {

std::vector<std::uint8_t> load_europe_rom(const std::string& rom_dir) {
    std::vector<std::uint8_t> rom;
    const std::string p = rom_dir + "/Secret of Evermore (Europe).sfc";
    load_rom(std::wstring(p.begin(), p.end()), rom);
    return rom;
}

}  // namespace

// Ton-RAM von Lied 1 aus den Ladeskripten der ROM (audio/song_data) gegen den Mesen-Abzug nach dem Hochladen, dann
// der Nachbau mit diesem Ton-RAM (statt des Abzugs) gegen den echten Treiber: 30 s PCM bit-gleich. Damit ist der
// Weg ROM -> eigene Daten -> Ton ohne Emulator-Abzug belegt.
EVERMORE_TEST_DATA(audio_song_from_rom_matches_original) {
    const std::string dir = apu_dir(rom_dir);
    if (!have_file(dir + "s1_aram.bin")) {
        check(false, "APU-Abzüge fehlen in " + dir);
        return;
    }
    const std::vector<std::uint8_t> rom = load_europe_rom(rom_dir);
    check(!rom.empty(), "Europa-ROM geladen");
    std::string err;
    const std::vector<audio::UploadBlock> s0 = audio::upload_script(rom, 0, err), s1 = audio::upload_script(rom, 1, err);
    check(s0.size() == 407 && s1.size() == 34, "Ladeskripte: Lied 0 mit 407, Lied 1 mit 34 Blöcken (" +
                                                   std::to_string(s0.size()) + ", " + std::to_string(s1.size()) + ")");
    static std::uint8_t aram[0x10000];
    std::vector<bool> written;
    check(audio::build_song_aram(rom, 1, aram, err, &written), "Ton-RAM für Lied 1 gebaut " + err);
    const test::ApuDump start = test::load_apu_dump(dir + "s1_");
    int count = 0, diff = 0;
    for (int a = 0; a < 0x10000; ++a) {
        if (!written[static_cast<size_t>(a)]) continue;
        ++count;
        // $1087-$108E liegen im Treiber-Abbild, sind aber die Kommando-Warteschlange (Laufzeitdaten)
        if (a >= 0x1087 && a <= 0x108E) continue;
        if (aram[a] != start.aram[static_cast<size_t>(a)]) ++diff;
    }
    check(diff == 0, "alle " + std::to_string(count) + " geladenen Bytes gleich dem Abzug (" + std::to_string(diff) +
                         " Unterschiede)");

    constexpr std::size_t kSamples = 32040 * 30;
    test::ApuOracle o;
    o.load(start);
    o.set_port_log(test::load_port_log(dir + "s1_ports.txt"));
    audio::Apu apu;
    copy_state(o, apu);
    std::copy(aram, aram + 0x10000, apu.ram);  // eigene Daten statt des Abzugs
    // Der Treiber liest beim Liedstart für stille Stimmen den Eintrag von Sample 0 ($1F00) und den Kopf davor
    // (Rauschflag, Rauschfrequenz). Kein Ladeskript schreibt diesen Eintrag: im Original steht dort, was beim
    // Einschalten im Ton-RAM lag (in Mesen2 zufällig, je Lauf anders). Hat der Kopf das Rauschflag, setzt der
    // Treiber die Rauschfrequenz im FLG-Register, und das Rauschen späterer Instrumente klingt anders. Für den
    // Vergleich werden genau diese 7 Byte aus dem Abzug übernommen; die Engine selbst beginnt mit Nullen.
    for (std::uint16_t a = 0x1F00; a < 0x1F04; ++a) apu.ram[a] = start.aram[a];
    const std::uint16_t s0start = static_cast<std::uint16_t>(apu.ram[0x1F00] | apu.ram[0x1F01] << 8);
    for (int k = 3; k >= 1; --k) {
        const auto a = static_cast<std::uint16_t>(s0start - k);
        if (!written[a]) apu.ram[a] = start.aram[a];
    }
    audio::Driver drv(apu);
    drv.enter();
    drv.run_samples(kSamples);
    o.run_samples(kSamples);
    size_t first = kSamples * 2;
    for (size_t k = 0; k < kSamples * 2; ++k)
        if (apu.samples[k] != o.samples[k]) {
            first = k;
            break;
        }
    check(drv.unsupported_pc() == 0 && first == kSamples * 2,
          "Lied 1 aus der ROM: 30 s PCM bit-gleich zum echten Treiber" +
              (first < kSamples * 2 ? " (erster Unterschied bei Sample " + std::to_string(first / 2) + ")"
                                    : std::string()));
}

// Musik der Engine (audio/music) ohne Abzug, nur aus der ROM: Lied 1 wie beim Titelbild starten und 90 s erzeugen.
// Kein nicht nachgebauter Pfad, hörbarer Pegel. Mit EVERMORE_AUDIO_WAV=<datei> wird das Ergebnis als WAV
// geschrieben (zum Anhören, nicht im Repo).
EVERMORE_TEST_DATA(audio_music_title_song) {
    const std::vector<std::uint8_t> rom = load_europe_rom(rom_dir);
    audio::Music music(rom);
    std::string err;
    check(music.play(1, err), "Lied 1 gestartet " + err);
    std::vector<std::int16_t> pcm(static_cast<size_t>(audio::kSampleRate) * 90 * 2);
    music.render(pcm.data(), pcm.size() / 2);
    check(music.unsupported_pc() == 0,
          "90 s ohne nicht nachgebauten Treiberpfad (erster: $" + hex(music.unsupported_pc(), 4) + ")");
    double sum = 0;
    int peak = 0;
    for (std::int16_t v : pcm) {
        sum += static_cast<double>(v) * v;
        peak = std::max(peak, std::abs(static_cast<int>(v)));
    }
    const double rms = std::sqrt(sum / static_cast<double>(pcm.size()));
    check(rms > 300, "Pegel: RMS " + std::to_string(static_cast<int>(rms)) + ", Spitze " + std::to_string(peak));
    wchar_t wav[MAX_PATH] = {};
    if (GetEnvironmentVariableW(L"EVERMORE_AUDIO_WAV", wav, MAX_PATH) > 0)
        check(audio::write_wav(wav,
                               std::vector<std::int16_t>(pcm.begin(), pcm.begin() + audio::kSampleRate * 32 * 2),
                               audio::kSampleRate),
              "WAV geschrieben (32 s, das Lied endet nach etwa 28 s)");
}

// Im Hintergrundmodus (alle Testläufe) öffnet die Tonausgabe kein Gerät.
EVERMORE_TEST(audio_output_silent_in_background) {
    const bool was = background_mode();
    set_background_mode(true);
    audio::AudioOut out;
    const bool started = out.start(
        [](std::int16_t* lr, std::size_t n) { std::fill(lr, lr + n * 2, std::int16_t{0}); }, audio::kSampleRate);
    check(!started && !out.running(), "Hintergrundmodus: keine Tonausgabe");
    set_background_mode(was);
}

// Wie audio_song_from_rom_matches_original, aber gegen einen Lauf des Originals mit gelöschtem RAM beim Einschalten
// (Mesen2 --snes.ramPowerOnState=AllZeros, Abzug s1z_): dann liegt auch im Original an $1F00 eine Null, und das
// Ton-RAM der Engine aus der ROM wird ohne jede Übernahme aus dem Abzug verglichen.
EVERMORE_TEST_DATA(audio_song_from_rom_matches_zero_ram_original) {
    const std::string dir = apu_dir(rom_dir);
    if (!have_file(dir + "s1z_aram.bin")) {
        check(false, "Abzug mit gelöschtem RAM fehlt in " + dir + " (apu_dump.lua mit ramPowerOnState=AllZeros)");
        return;
    }
    const std::vector<std::uint8_t> rom = load_europe_rom(rom_dir);
    std::string err;
    static std::uint8_t aram[0x10000];
    check(audio::build_song_aram(rom, 1, aram, err), "Ton-RAM für Lied 1 gebaut " + err);
    const test::ApuDump start = test::load_apu_dump(dir + "s1z_");
    check(start.ok && start.num("spc.pc") == 0x0700, "Abzug beim Einsprung in den Treiber ($0700)");
    constexpr std::size_t kSamples = 32040 * 30;
    test::ApuOracle o;
    check(o.load(start), "alle Stimmen im Abzug still");
    o.set_port_log(test::load_port_log(dir + "s1z_ports.txt"));
    audio::Apu apu;
    copy_state(o, apu);
    std::copy(aram, aram + 0x10000, apu.ram);  // nur eigene Daten
    audio::Driver drv(apu);
    drv.enter();
    drv.run_samples(kSamples);
    o.run_samples(kSamples);
    size_t first = kSamples * 2;
    for (size_t k = 0; k < kSamples * 2; ++k)
        if (apu.samples[k] != o.samples[k]) {
            first = k;
            break;
        }
    check(drv.unsupported_pc() == 0 && first == kSamples * 2,
          "Lied 1 nur aus der ROM: 30 s PCM bit-gleich zum Original mit gelöschtem RAM" +
              (first < kSamples * 2 ? " (erster Unterschied bei Sample " + std::to_string(first / 2) + ")"
                                    : std::string()));
}

namespace {

// Abschnitt des Slice-Laufs (tools/mesen/apu_slice.lua): Abzug beim n-ten Einsprung in den Treiber und die
// Kommandos der SNES-CPU bis zum nächsten Sprung in den Lader ($0000), end = dessen Takt (-1: Lauf endet vorher).
struct Segment {
    test::ApuDump start;
    std::vector<test::PortWrite> writes;
    long long end = -1;
    int frame = 0, song = 0;
};

Segment load_segment(const std::string& dir, int n) {
    Segment s;
    s.start = test::load_apu_dump(dir + "e" + std::to_string(n) + "_");
    std::ifstream f(dir + "ports.txt");
    std::string line;
    int cur = 0;
    auto field = [&line](const char* key) {
        const size_t p = line.find(key);
        return p == std::string::npos ? std::string() : line.substr(p + std::strlen(key));
    };
    while (std::getline(f, line)) {
        if (line.rfind("entry ", 0) == 0) {
            cur = std::atoi(field("n=").c_str());
            if (cur == n) {
                s.frame = std::atoi(field("frame=").c_str());
                s.song = std::atoi(field("song=").c_str());
            }
        } else if (line.rfind("upload ", 0) == 0) {
            if (cur == n) s.end = std::atoll(field("spccycle=").c_str());
            cur = 0;
        } else if (cur == n) {
            if (const auto w = test::parse_port_line(line)) s.writes.push_back(*w);
        }
    }
    return s;
}

}  // namespace

// Alle Lieder und Klänge des Slices in Spielreihenfolge (docs/slice.md): je Einsprung in den Treiber nach einem
// Hochladen der Nachbau gegen den echten Treiber bis zum nächsten Hochladen, mit den Kommandos, die das Spiel im
// Slice-Lauf schickt (Mesen2 mit gelöschtem RAM, Eingaben wie im Orakel). Abzüge: <rom-ordner>/../apu/slice/
// (soe.spc_slice in secret-of-evermore-re).
EVERMORE_TEST_DATA(audio_slice_matches_original) {
    const std::string dir = apu_dir(rom_dir) + "slice/";
    if (!have_file(dir + "e1_aram.bin")) return skip("Slice-Abzüge fehlen in " + dir);
    int total = 0, exact = 0;
    // EVERMORE_AUDIO_SEGMENT=<n>: nur diesen Abschnitt (beim Nachbauen)
    char only[16] = {};
    const int only_n = GetEnvironmentVariableA("EVERMORE_AUDIO_SEGMENT", only, sizeof(only)) > 0 ? std::atoi(only) : 0;
    char cov_path[MAX_PATH] = {};
    const bool coverage = GetEnvironmentVariableA("EVERMORE_AUDIO_COVERAGE", cov_path, MAX_PATH) > 0;
    if (coverage) g_coverage.assign(0x10000, 0);
    // Der erste Sprung nach $0700 (Bild 311) führt den 212-Byte-Lader aus, der vor dem Treiber hochgeladen wird; der
    // Treiber selbst beginnt mit dem zweiten.
    for (int n = 2; have_file(dir + "e" + std::to_string(n) + "_aram.bin"); ++n) {
        if (only_n && n != only_n) continue;
        Segment s = load_segment(dir, n);
        if (!s.start.ok) {
            check(false, "Abzug e" + std::to_string(n) + " unvollständig");
            continue;
        }
        // bis zum Sprung in den Lader, für den letzten Abschnitt 60 s
        const long long start = s.start.num("spc.cycle");
        const std::size_t n_samples =
            s.end > start ? static_cast<std::size_t>((s.end - start) / 64) : static_cast<std::size_t>(32040 * 60);
        const std::string label = "Einsprung " + std::to_string(n) + " (Bild " + std::to_string(s.frame) + ", Lied " +
                                  std::to_string(s.song) + ")";
        ++total;
        if (compare_driver(label, s.start, std::move(s.writes), n_samples)) ++exact;
    }
    if (coverage) {
        if (FILE* fc = std::fopen(cov_path, "wb")) {
            for (size_t pc = 0; pc < 0x10000; ++pc)
                if (g_coverage[pc]) std::fprintf(fc, "%04zX %u\n", pc, g_coverage[pc]);
            std::fclose(fc);
        }
        g_coverage.clear();
    }
    if (!only_n) progress("audio_slice_segments", exact, total);
}

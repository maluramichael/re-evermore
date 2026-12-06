// Ton: S-DSP (third_party/snes_dsp), Referenz-APU (audio_oracle) und später Sequenzer und Extraktion
// (engine/audio). Die Fälle mit Spieldaten brauchen neben der ROM die APU-Abzüge aus Mesen2 unter
// <rom-ordner>/../apu (tools/mesen/apu_dump.lua in secret-of-evermore-re, nicht im Repo).
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "audio/apu.h"
#include "audio/driver.h"
#include "audio_oracle.h"
#include "check.h"
#include "snes_dsp.h"

using namespace evermore;
using evermore::test::check;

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

// Der Nachbau des Soundtreibers (engine/audio/driver) gegen den echten Treiber in der Referenz-APU, beide ab dem
// Abzug beim Einsprung nach dem Hochladen von Lied 1 und mit denselben Kommandos der SNES-CPU: gleiche Ablaufpunkte
// zum gleichen Takt, gleiche DSP-Schreibzugriffe (Takt, Register, Wert) und bit-gleiche 32-kHz-Ausgabe über 30 s.
EVERMORE_TEST_DATA(audio_driver_matches_original) {
    const std::string dir = apu_dir(rom_dir);
    if (!have_file(dir + "s1_aram.bin")) {
        check(false, "APU-Abzüge fehlen in " + dir);
        return;
    }
    const test::ApuDump start = test::load_apu_dump(dir + "s1_");
    constexpr std::size_t kSamples = 32040 * 30;

    // Nachbau
    test::ApuOracle o;
    o.load(start);
    o.set_port_log(test::load_port_log(dir + "s1_ports.txt"));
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
    drv.run_samples(kSamples);
    check(drv.unsupported_pc() == 0, "kein nicht nachgebauter Pfad (erster: $" + hex(drv.unsupported_pc(), 4) + ")");

    // Original
    std::vector<std::pair<std::uint16_t, std::uint64_t>> trace;
    o.on_dsp_write = [&](std::uint64_t c, std::uint8_t r, std::uint8_t v) { theirs.push_back({c, r, v}); };
    o.on_exec = [&](std::uint16_t pc) {
        if (marked[pc]) trace.emplace_back(pc, o.cycle);
    };
    o.run_samples(kSamples);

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

    // Ablaufpunkte
    size_t n = std::min(marks.size(), trace.size()), i = 0;
    while (i < n && marks[i] == trace[i]) ++i;
    std::string where;
    if (i < n || marks.size() != trace.size()) {
        where = " erster Unterschied bei Nr. " + std::to_string(i);
        for (size_t k = i >= 12 ? i - 12 : 0; k < i + 3 && k < std::max(marks.size(), trace.size()); ++k) {
            where += "\n       Nachbau " +
                     (k < marks.size() ? "$" + hex(marks[k].first, 4) + " @" + std::to_string(marks[k].second) : "-") +
                     "   Original " +
                     (k < trace.size() ? "$" + hex(trace[k].first, 4) + " @" + std::to_string(trace[k].second) : "-");
        }
    }
    check(where.empty(), "Ablaufpunkte gleich (" + std::to_string(marks.size()) + ")" + where);

    // DSP-Schreibzugriffe
    n = std::min(ours.size(), theirs.size());
    i = 0;
    while (i < n && ours[i] == theirs[i]) ++i;
    std::string dw;
    if (i < n || ours.size() != theirs.size()) {
        dw = " erster Unterschied bei Nr. " + std::to_string(i);
        for (size_t k = i >= 2 ? i - 2 : 0; k < i + 3 && k < std::max(ours.size(), theirs.size()); ++k) {
            auto f = [](const std::vector<DspWrite>& v, size_t j) {
                return j < v.size() ? "$" + hex(v[j].reg, 2) + "=" + hex(v[j].value, 2) + " @" + std::to_string(v[j].cycle)
                                    : std::string("-");
            };
            dw += "\n       Nachbau " + f(ours, k) + "   Original " + f(theirs, k);
        }
    }
    check(dw.empty(), "DSP-Schreibzugriffe gleich (" + std::to_string(ours.size()) + ")" + dw);

    // PCM
    const size_t len = std::min(apu.samples.size(), o.samples.size());
    size_t first = len;
    for (size_t k = 0; k < len; ++k)
        if (apu.samples[k] != o.samples[k]) {
            first = k;
            break;
        }
    check(len >= kSamples * 2 && first == len,
          "PCM bit-gleich über " + std::to_string(len / 2) + " Samples (" + std::to_string(len / 2 / 32040) +
              " s)" + (first < len ? ", erster Unterschied bei Sample " + std::to_string(first / 2) : ""));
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

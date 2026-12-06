// Ton: S-DSP (third_party/snes_dsp), Referenz-APU (audio_oracle) und später Sequenzer und Extraktion
// (engine/audio). Die Fälle mit Spieldaten brauchen neben der ROM die APU-Abzüge aus Mesen2 unter
// <rom-ordner>/../apu (tools/mesen/apu_dump.lua in secret-of-evermore-re, nicht im Repo).
#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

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
}

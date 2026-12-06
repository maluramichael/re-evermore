// Einschalten bis Titel (engine/scene/boot): der PpuState der Szene Bild für Bild gegen Mesen2-Abzüge desselben
// Kaltstarts. Die Abzüge erzeugt secret-of-evermore-re/tools/mesen/title_dump.lua (Aufruf in docs/title.md dort,
// Kurzform: uv run python -m soe.title dump <ordner>), sie liegen nicht im Repo, sondern unter
// <rom-ordner>/../title/oracle/ (lokal also .local/title/oracle/ im Hauptarbeitsbaum):
//   regs.txt    je Bild: F und die rohen Register (Reihenfolge wie PpuRegs)
//   cgram.bin   je Bild 512 Byte, oam.bin je Bild 544 Byte, vram.txt je Bild F und FNV-1a 32 des VRAM
//   fNNNNN_vram.bin, _cgram.bin, _oam.bin: ganze Abzüge an Prüfpunkten
// Der Abzug entsteht wie das Slice-Orakel (docs/slice.md) mit RAM-Einschaltzustand Nullen, Controller an Port 1 und
// leerem SRAM; mit Zufalls-RAM verschiebt sich die Titelszene von Lauf zu Lauf. Verglichen wird daher ab Bild 1 alles
// (VRAM, CGRAM und OAM sind bis zum ersten Schreiben 0). Nach hinten reicht der Vergleich so weit, wie die Szene
// nachbaut (BootScene::kLastFrame, kExactPalettes, kExactVram).
#include <windows.h>

#include <cstdio>
#include <format>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "rom/rom_check.h"
#include "scene/boot.h"
#include "scene/ppu_writer.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;

namespace {

constexpr int kVramFrom = 1, kCgramFrom = 1, kOamFrom = 1;

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(f), {});
}

struct Oracle {
    std::map<int, std::vector<unsigned>> regs;  // Bild -> 44 Werte
    std::map<int, std::uint32_t> vram_hash;
    std::vector<std::uint8_t> cgram, oam;  // ab Bild first, je Bild 512 bzw. 544 Byte
    int first = 0, last = 0;
};

bool load_oracle(const std::string& dir, Oracle& o) {
    std::ifstream regs(dir + "/regs.txt");
    if (!regs) return false;
    std::string line;
    while (std::getline(regs, line)) {
        std::istringstream in(line);
        int f = 0;
        if (!(in >> f)) continue;
        std::vector<unsigned> v;
        unsigned x = 0;
        while (in >> std::hex >> x) v.push_back(x);
        o.regs[f] = v;
    }
    std::ifstream vh(dir + "/vram.txt");
    int f = 0;
    unsigned h = 0;
    while (vh >> std::dec >> f >> std::hex >> h) o.vram_hash[f] = h;
    o.cgram = read_file(dir + "/cgram.bin");
    o.oam = read_file(dir + "/oam.bin");
    if (o.regs.empty()) return false;
    o.first = o.regs.begin()->first;
    o.last = o.regs.rbegin()->first;
    return true;
}

std::vector<unsigned> regs_values(const PpuRegs& r) {
    auto u16 = [](std::int16_t v) { return static_cast<unsigned>(static_cast<std::uint16_t>(v)); };
    return {r.inidisp,  r.obsel,       r.bgmode,      r.mosaic,   r.bgsc[0],  r.bgsc[1],  r.bgsc[2],  r.bgsc[3],
            r.bg12nba,  r.bg34nba,     r.hofs[0],     r.hofs[1],  r.hofs[2],  r.hofs[3],  r.vofs[0],  r.vofs[1],
            r.vofs[2],  r.vofs[3],     r.m7sel,       u16(r.m7a), u16(r.m7b), u16(r.m7c), u16(r.m7d), u16(r.m7x),
            u16(r.m7y), u16(r.m7hofs), u16(r.m7vofs), r.w12sel,   r.w34sel,   r.wobjsel,  r.wh0,      r.wh1,
            r.wh2,      r.wh3,         r.wbglog,      r.wobjlog,  r.tm,       r.ts,       r.tmw,      r.tsw,
            r.cgwsel,   r.cgadsub,     r.fixed_color, r.setini};
}

const char* const kRegNames[] = {"inidisp", "obsel",   "bgmode",      "mosaic",  "bgsc0",  "bgsc1",   "bgsc2", "bgsc3",
                                 "bg12nba", "bg34nba", "hofs0",       "hofs1",   "hofs2",  "hofs3",   "vofs0", "vofs1",
                                 "vofs2",   "vofs3",   "m7sel",       "m7a",     "m7b",    "m7c",     "m7d",   "m7x",
                                 "m7y",     "m7hofs",  "m7vofs",      "w12sel",  "w34sel", "wobjsel", "wh0",   "wh1",
                                 "wh2",     "wh3",     "wbglog",      "wobjlog", "tm",     "ts",      "tmw",   "tsw",
                                 "cgwsel",  "cgadsub", "fixed_color", "setini"};

std::uint32_t fnv1a(const std::vector<std::uint8_t>& d) {
    std::uint32_t h = 0x811C9DC5u;
    for (std::uint8_t b : d) h = (h ^ b) * 0x01000193u;
    return h;
}

// Erste Abweichung als Text, leer bei Gleichheit.
std::string diff_regs(const PpuRegs& mine, const std::vector<unsigned>& want) {
    const auto have = regs_values(mine);
    if (want.size() != have.size()) return "Abzug hat " + std::to_string(want.size()) + " Registerwerte";
    for (size_t i = 0; i < have.size(); ++i)
        if (have[i] != want[i]) {
            char b[96];
            std::snprintf(b, sizeof b, "%s %X statt %X", kRegNames[i], have[i], want[i]);
            return b;
        }
    return {};
}

std::string diff_bytes(const std::uint8_t* mine, const std::uint8_t* want, size_t n) {
    for (size_t i = 0; i < n; ++i)
        if (mine[i] != want[i]) {
            char b[96];
            std::snprintf(b, sizeof b, "Byte %zX: %02X statt %02X", i, mine[i], want[i]);
            return b;
        }
    return {};
}

// Alle Prüfpunkt-Abzüge fNNNNN_vram.bin im Ordner.
std::vector<int> checkpoints(const std::string& dir) {
    std::vector<int> out;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "\\f*_vram.bin").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        out.push_back(std::atoi(fd.cFileName + 1));
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return out;
}

// Zählt Abweichungen einer Art und zeigt die ersten drei.
struct Tally {
    const char* what;
    int compared = 0, bad = 0, first = 0, last = 0;
    void add(int frame, const std::string& d) {
        if (compared++ == 0) first = frame;
        last = frame;
        if (d.empty()) return;
        if (++bad <= 3) std::printf("     Bild %d %s: %s\n", frame, what, d.c_str());
    }
};

// Prüfpunkte des Slice-Orakels (docs/slice.md): Ordner mit state.json ("frame": N), vram.bin, cgram.bin, oam.bin.
struct SliceCheckpoint {
    std::string dir, name;
    int frame = -1;
};

std::vector<SliceCheckpoint> slice_checkpoints(const std::string& root) {
    std::vector<SliceCheckpoint> out;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((root + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.') continue;
        const std::string dir = root + "/" + fd.cFileName;
        const auto js = read_file(dir + "/state.json");
        const std::string text(js.begin(), js.end());
        const size_t at = text.find("\"frame\":");
        if (at == std::string::npos) continue;
        out.push_back({dir, fd.cFileName, std::atoi(text.c_str() + at + 8)});
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return out;
}

}  // namespace

EVERMORE_TEST(title_ppu_writer_latches) {
    PpuRegs r;
    PpuRegWriter w;
    w.write_pair(r, 0x210D, 0x0128);  // BG1HOFS: erst niedriges, dann hohes Byte
    check(r.hofs[0] == 0x128, "HOFS aus zwei Schreibzugriffen");
    check(r.m7hofs == 0x128, "$210D setzt auch M7HOFS");
    w.write_pair(r, 0x210E, 0xFFFF);
    check(r.m7vofs == -1 && r.vofs[0] == 0x3FF, "M7VOFS als 16-Bit-Wort wie geschrieben, VOFS 10 Bit");
    w.write_pair(r, 0x2110, 0xFFC7);
    check(r.vofs[1] == 0x3C7, "VOFS auf 10 Bit");
    w.write(r, 0x211B, 0xFF);
    w.write(r, 0x211B, 0x0F);
    w.write(r, 0x211C, 0x01);
    check(r.m7a == 0x0FFF && r.m7b == 0x010F, "Mode-7-Register teilen ein Latch (Multiplikator wie $8CB3C5)");
    w.write(r, 0x2132, 0xE0 | 3);
    w.write(r, 0x2132, 0x40 | 9);
    check(r.fixed_color == ((3 << 10) | (9 << 5) | 3), "Fixfarbe kanalweise");
}

EVERMORE_TEST_DATA(title_boot_matches_mesen) {
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return evermore::test::skip("keine Europa-ROM");
    const BootData data = extract_boot(rom);
    check(data.logo_chr.size() == 0x1800 && data.presents_chr.size() == 0x1400, "Logo-Daten aus der ROM");

    const std::string dir = rom_dir + "/../title/oracle";
    Oracle o;
    if (!load_oracle(dir, o)) {
        return evermore::test::skip("keine Mesen-Abzüge in " + dir +
                                    " (erzeugen: secret-of-evermore-re/docs/title.md)");
    }
    const int last = std::min(o.last, BootScene::kLastFrame);
    std::map<int, bool> full;
    for (int f : checkpoints(dir)) full[f] = true;

    // Takt für Takt (docs/plan.md): die Szene macht je Bild einen Takt der Hauptschleife. Das Original verliert ab
    // dem Blitz Takte (Bild 1636 zeigt noch den Stand von 1635, VRAM-Abzug); ab dort wird Bild F des Orakels mit dem
    // Szenenbild ticks(F) + 505 verglichen (ticks.txt: Durchläufe von $90A1B9 vor Bild F). Davor schwankt ticks.txt um
    // einen Takt, weil ein Durchlauf den Bildanfang überspannen kann, Register und VRAM zeigen dort aber genau einen
    // Takt je Bild.
    std::map<int, int> ticks;
    {
        std::ifstream in(dir + "/ticks.txt");
        for (int fr = 0, t = 0; in >> fr >> t;) ticks[fr] = t;
    }
    constexpr int kFirstLostTick = 1636, kTickToFrame = 505;
    auto scene_frame = [&](int f) {
        const auto it = ticks.find(f);
        return f >= kFirstLostTick && it != ticks.end() ? it->second + kTickToFrame : f;
    };

    BootScene scene(data, rom);
    Tally regs{"Register"}, vram{"VRAM"}, cgram{"CGRAM"}, oam{"OAM"}, vfull{"VRAM ganz"};
    for (int f = o.first; f <= last; ++f) {
        while (scene.frame() < scene_frame(f)) scene.step();
        const PpuState& s = scene.state();
        const int idx = f - o.first;
        regs.add(f, diff_regs(s.regs, o.regs[f]));
        const bool vram_defined = f <= 386 || f >= 507;  // 387-506: Ladebilder in der Zwangsaustastung
        if (f >= kVramFrom && f <= BootScene::kExactVram && vram_defined && o.vram_hash.count(f))
            vram.add(f, fnv1a(s.vram) == o.vram_hash[f] ? "" : "Prüfsumme verschieden");
        if (f >= kCgramFrom && f <= BootScene::kExactPalettes && o.cgram.size() >= (idx + 1) * 512u) {
            std::uint8_t mine[512];
            for (int i = 0; i < 256; ++i) {
                mine[2 * i] = static_cast<std::uint8_t>(s.cgram[i]);
                mine[2 * i + 1] = static_cast<std::uint8_t>(s.cgram[i] >> 8);
            }
            cgram.add(f, diff_bytes(mine, o.cgram.data() + idx * 512, 512));
        }
        if (f >= kOamFrom && f <= BootScene::kExactPalettes && o.oam.size() >= (idx + 1) * 544u)
            oam.add(f, diff_bytes(s.oam.data(), o.oam.data() + idx * 544, 544));
        if (full.count(f) && f <= BootScene::kExactVram && vram_defined) {
            char name[32];
            std::snprintf(name, sizeof name, "/f%05d_vram.bin", f);
            const auto want = read_file(dir + name);
            if (want.size() == s.vram.size()) vfull.add(f, diff_bytes(s.vram.data(), want.data(), want.size()));
        }
        // Nach Bild 1636 nur die Kartenebenen: Tilemaps BG1/BG2 ($0000-$0FFF, Titelschrift über die Kartenobjekte)
        // und BG-Zeichen ($4000-$BFFF); die Sprites ab $C000 baut die Figuren-Engine. Noch offen (Stand: 1800, 1884,
        // 2000, 2121 gleich; 1700 mitten im Stempeln der Titelschrift und 2300 ein Animationsbyte verschieden), daher
        // nur gemeldet, nicht geprüft.
        if (full.count(f) && f > BootScene::kExactVram && f <= last) {
            char name[32];
            std::snprintf(name, sizeof name, "/f%05d_vram.bin", f);
            const auto want = read_file(dir + name);
            if (want.size() == s.vram.size()) {
                std::string d = diff_bytes(s.vram.data(), want.data(), 0x1000);
                if (d.empty()) d = diff_bytes(s.vram.data() + 0x4000, want.data() + 0x4000, 0x8000);
                std::printf("     Bild %d Kartenebenen: %s\n", f, d.empty() ? "gleich" : d.c_str());
            }
        }
    }
    // Zusätzlich die Prüfpunkte des Slice-Orakels, soweit die Szene reicht (ab Prüfpunkt 16 drückt es Start).
    Tally sl{"Slice-Prüfpunkt"};
    for (const SliceCheckpoint& cp : slice_checkpoints(rom_dir + "/../oracle")) {
        if (cp.frame < 1 || cp.frame > BootScene::kExactPalettes) continue;
        BootScene sc(data, rom);
        while (sc.frame() < cp.frame) sc.step();
        const PpuState& s = sc.state();
        std::string d;
        const auto cg = read_file(cp.dir + "/cgram.bin"), ob = read_file(cp.dir + "/oam.bin");
        std::uint8_t mine[512];
        for (int i = 0; i < 256; ++i) {
            mine[2 * i] = static_cast<std::uint8_t>(s.cgram[i]);
            mine[2 * i + 1] = static_cast<std::uint8_t>(s.cgram[i] >> 8);
        }
        if (cg.size() == 512) d = diff_bytes(mine, cg.data(), 512);
        if (d.empty() && ob.size() == 544) d = diff_bytes(s.oam.data(), ob.data(), 544);
        if (d.empty() && cp.frame <= BootScene::kExactVram && (cp.frame <= 386 || cp.frame >= 507)) {
            const auto vr = read_file(cp.dir + "/vram.bin");
            if (vr.size() == s.vram.size()) d = diff_bytes(s.vram.data(), vr.data(), vr.size());
        }
        sl.add(cp.frame, d.empty() ? d : cp.name + ": " + d);
    }
    if (sl.compared == 0) std::printf("     keine Slice-Prüfpunkte unter %s/../oracle\n", rom_dir.c_str());
    for (const Tally* t : {&regs, &vram, &cgram, &oam, &vfull, &sl}) {
        std::string msg = std::string(t->what) + ": " + std::to_string(t->compared - t->bad) + " von " +
                          std::to_string(t->compared) + " Bildern gleich";
        if (t->compared > 0) msg += " (Bilder " + std::to_string(t->first) + " bis " + std::to_string(t->last) + ")";
        check(t->bad == 0, msg);
    }
    check(regs.compared > 0 && vram.compared > 0 && vfull.compared > 0, "Abzüge enthalten Register und VRAM");
}

// Tonbefehle der Titelszene gegen den Port-Mitschnitt des Slice-Orakels (.local/apu/slice/ports.txt, docs/audio.md
// dort; START in Bild 2153 wie im Orakel, die Szene sieht ihn wie BootStage ein Bild später). Verglichen wird die
// Folge der Befehle bis zum abgeschalteten Bild. Ausgenommen ist, was engine/audio für ein Lied selbst schickt
// ($8C85E7: $1C $8080, $1A, Hochladen $0E, danach $02 und Start $06).
EVERMORE_TEST_DATA(title_sound_commands_match_ports) {
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return evermore::test::skip("keine Europa-ROM");
    std::ifstream in(rom_dir + "/../apu/slice/ports.txt");
    if (!in) return evermore::test::skip("kein Port-Mitschnitt unter " + rom_dir + "/../apu/slice");
    std::vector<SoundCommand> want;
    std::map<int, unsigned> port;
    for (std::string line; std::getline(in, line);) {
        int f = 0, p = 0;
        unsigned v = 0;
        if (std::sscanf(line.c_str(), "frame=%d port=%d value=%u", &f, &p, &v) != 3) continue;
        port[p] = v;
        if (p == 3 && f >= 380 && f < 2173)
            want.push_back({static_cast<std::uint8_t>(v), static_cast<std::uint16_t>(port[0] | port[1] << 8)});
    }
    std::vector<SoundCommand> kept;
    for (std::size_t i = 0; i < want.size(); ++i) {
        const std::uint8_t c = want[i].command;
        if (c == 0x0E && kept.size() >= 2) {
            kept.resize(kept.size() - 2);
        } else if (c != 0x02 && c != 0x06) {
            kept.push_back(want[i]);
        }
    }
    const BootData data = extract_boot(rom);
    BootScene scene(data, rom);
    std::vector<SoundCommand> have;
    while (!scene.title_faded() && scene.frame() < 2400) {
        scene.step(scene.frame() + 1 == 2154 ? BootScene::kPadStart : 0);
        have.insert(have.end(), scene.sound().out.begin(), scene.sound().out.end());
    }
    std::string text;
    for (const SoundCommand& c : have) text += std::format(" {:02X}:{:X}", c.command, c.param);
    check(have == kept,
          std::to_string(have.size()) + " Tonbefehle wie im Mitschnitt (" + std::to_string(kept.size()) + "):" + text);
    check(scene.title_exit() == BootScene::TitleExit::Start && scene.sound().faded_out,
          "mit Start: Ausgang zur Namenseingabe, Musik aus");
}

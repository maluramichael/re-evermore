// Einschalten bis Titel (engine/scene/boot): der PpuState der Szene Bild für Bild gegen Mesen2-Abzüge desselben
// Kaltstarts. Die Abzüge erzeugt secret-of-evermore-re/tools/mesen/title_dump.lua (Aufruf in docs/title.md dort,
// Kurzform: uv run python -m soe.title dump <ordner>), sie liegen nicht im Repo, sondern unter
// <rom-ordner>/../title/oracle/ (lokal also .local/title/oracle/ im Hauptarbeitsbaum):
//   regs.txt    je Bild: F und die rohen Register (Reihenfolge wie PpuRegs)
//   cgram.bin   je Bild 512 Byte, oam.bin je Bild 544 Byte, vram.txt je Bild F und FNV-1a 32 des VRAM
//   fNNNNN_vram.bin, _cgram.bin, _oam.bin: ganze Abzüge an Prüfpunkten
//   nmi.txt, passes.txt: je Bild der NMI davor, je Takt die Bilder seit dem vorigen (tools/mesen/title_sprite_probe.lua
//               mit tools/title_passes.py dort, docs/title.md "Lost ticks")
// Der Abzug entsteht wie das Slice-Orakel (docs/slice.md) mit RAM-Einschaltzustand Nullen, Controller an Port 1 und
// leerem SRAM; mit Zufalls-RAM verschiebt sich die Titelszene von Lauf zu Lauf. Verglichen wird daher ab Bild 1 alles
// (VRAM, CGRAM und OAM sind bis zum ersten Schreiben 0). Nach hinten reicht der Vergleich so weit, wie die Szene
// nachbaut (BootScene::kLastFrame). Zufall je Takt aus dem Skript-Mitschnitt (<rom-ordner>/../title/script).
#include "os_compat.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "core/format.h"
#include "core/span.h"

#include "check.h"
#include "re/filesystem.h"
#include "rom/rom_check.h"
#include "scene/actors.h"
#include "scene/boot.h"
#include "scene/effects.h"
#include "scene/fight.h"
#include "scene/ppu_writer.h"
#include "script/memory.h"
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
    std::error_code ec;
    for (const auto& entry : re::fs::directory_iterator(dir, ec)) {
        const std::string name = entry.path().filename().string();
        if (name.size() > 9 && name[0] == 'f' && name.compare(name.size() - 9, 9, "_vram.bin") == 0)
            out.push_back(std::atoi(name.c_str() + 1));
    }
    std::sort(out.begin(), out.end());  // wie FindFirstFile: nach Name, die Nummern haben feste Breite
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
        if (!ranges.empty() && ranges.back().second == frame - 1)
            ranges.back().second = frame;
        else
            ranges.emplace_back(frame, frame);
    }
    std::vector<std::pair<int, int>> ranges;  // verschiedene Bilder als Bereiche
    std::string bad_frames() const {
        std::string out;
        for (const auto& kv : ranges) {
            const auto& a = kv.first;
            const auto& b = kv.second;
            out += " " + (a == b ? std::to_string(a) : std::to_string(a) + "-" + std::to_string(b));
        }
        return out;
    }
};

// Prüfpunkte des Slice-Orakels (docs/slice.md): Ordner mit state.json ("frame": N), vram.bin, cgram.bin, oam.bin.
struct SliceCheckpoint {
    std::string dir, name;
    int frame = -1;
};

std::vector<SliceCheckpoint> slice_checkpoints(const std::string& root) {
    std::vector<SliceCheckpoint> out;
    std::error_code ec;
    for (const auto& entry : re::fs::directory_iterator(root, ec)) {
        const std::string name = entry.path().filename().string();
        if (!entry.is_directory(ec) || name[0] == '.') continue;
        const std::string dir = root + "/" + name;
        const auto js = read_file(dir + "/state.json");
        const std::string text(js.begin(), js.end());
        const size_t at = text.find("\"frame\":");
        if (at == std::string::npos) continue;
        out.push_back({dir, name, std::atoi(text.c_str() + at + 8)});
    }
    std::sort(out.begin(), out.end(),
              [](const SliceCheckpoint& a, const SliceCheckpoint& b) { return a.name < b.name; });
    return out;
}

// passes.txt: je Durchlauf ($0B19) die Bilder seit dem vorigen (NMI zwischen den Lesungen von $0100 in $8FDBFD).
std::map<std::uint32_t, int> load_pass_frames(const std::string& path) {
    std::map<std::uint32_t, int> out;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        std::uint32_t tick = 0;
        int frames = 0;
        if (s >> tick >> frames) out[tick] = frames;
    }
    return out;
}

// Zufall am Anfang jedes Takts aus dem Skript-Mitschnitt (Spalte 2 Takt $0B19, rng= Bytes $0133-$013A).
std::map<std::uint32_t, std::array<std::uint16_t, 4>> load_rng(const std::string& path) {
    std::map<std::uint32_t, std::array<std::uint16_t, 4>> out;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        int frame = 0;
        std::string tick, kv;
        if (!(s >> frame >> tick)) continue;
        while (s >> kv) {
            if (kv.rfind("rng=", 0) != 0 || kv.size() < 4 + 16) continue;
            std::array<std::uint16_t, 4> r{};
            for (int w = 0; w < 4; ++w) {
                const auto lo = std::stoul(kv.substr(4 + 4 * w, 2), nullptr, 16);
                const auto hi = std::stoul(kv.substr(6 + 4 * w, 2), nullptr, 16);
                r[static_cast<std::size_t>(w)] = static_cast<std::uint16_t>(lo | hi << 8);
            }
            out[static_cast<std::uint32_t>(std::stoul(tick, nullptr, 16))] = r;
        }
    }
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

// Ohne ROM kommen die Glieder eines Blitzes nicht voran: der Takt meldet den Fehler, statt ohne Ende anzuhängen.
EVERMORE_TEST(title_bolt_segments_bounded) {
    const std::vector<std::uint8_t> none;
    script::Vm vm{Bytes(none)};
    const SpriteRom rom(none);
    clear_effect_list(vm.mem);
    Fight fight(vm.mem, rom, nullptr);
    add_bolt(vm.mem, BoltLaunch{1, 0, 0, 0, 200, 0, 2, 0}, fight);
    std::vector<SpriteDraw> out;
    EffectTick tick{out};
    tick_effects(vm.mem, rom, fight, tick);
    check(!tick.error.empty() && out.size() == 64, "Blitz nach 64 Gliedern abgebrochen, mit Fehler: " + tick.error);
}

// $90DC58 und $90DCF5: auch ein Blitz trägt Blick, Stärke und Angriffsart; $23D1 ersetzt die Stärke einmal.
EVERMORE_TEST(title_bolt_slot_fields) {
    const std::vector<std::uint8_t> none;
    script::Vm vm{Bytes(none)};
    const SpriteRom rom(none);
    constexpr std::uint16_t kOwnerBlock = 0x3F01;
    vm.w16(kOwnerBlock + static_cast<std::uint16_t>(ActorWord::Facing), 8);
    clear_effect_list(vm.mem);
    const Fight fight(vm.mem, rom, nullptr);
    BoltLaunch bolt{kOwnerBlock};
    bolt.power = 7;
    bolt.kind = 2;
    add_bolt(vm.mem, bolt, fight);
    vm.w16(0x23D1, 99);
    add_bolt(vm.mem, bolt, fight);
    const auto slot = [&](int n, unsigned at) { return vm.r16(effect_list::kFirst + n * effect_list::kSize + at); };
    check(slot(0, 0x1A) == 8 && slot(0, 0x28) == 7 && slot(0, 0x2A) == 2, "Blick, Stärke und Angriffsart im Platz");
    check(slot(1, 0x28) == 99 && vm.r16(0x23D1) == 0, "$23D1 ersetzt die Stärke und ist danach leer");
}

// Der Fehler eines Effekts hält die Skript-VM an (ActorEngine nach dem Figurendurchlauf). Eine ROM aus Nullen: die
// Glieder des Blitzes kommen nicht voran.
EVERMORE_TEST(title_bolt_error_stops_the_script) {
    const std::vector<std::uint8_t> blank(0x300000, 0);
    script::Vm vm{Bytes(blank)};
    ActorEngine engine{Bytes(blank)};
    clear_effect_list(vm.mem);
    add_bolt(vm.mem, BoltLaunch{1, 0, 0, 0, 200, 0, 2, 0}, Fight(vm.mem, engine.rom(), nullptr));
    check(vm.error.empty(), "vor dem Durchlauf läuft die VM");
    engine.tick_standing(vm);
    check(vm.error.find("Blitz ohne Ende") != std::string::npos, "die VM steht: " + vm.error);
}

namespace {

// Start-Flag $495 im Skript-Mitschnitt: fl= sind die Bytes ab $22E9 (secret-of-evermore-re
// tools/mesen/title_script_trace.lua), je Byte zwei Hexziffern.
constexpr std::uint16_t kTraceFlagsFrom = 0x22E9;
constexpr int kStartFlag = 0x495;

// Takt ($0B19), in dem das Original nach Bild start_frame das Start-Flag gesetzt hat; -1, wenn nie.
int find_press_tick(const std::string& script_path, int start_frame) {
    const int byte = script::kVarsA + (kStartFlag >> 3) - kTraceFlagsFrom;
    // NOLINTNEXTLINE(bugprone-misplaced-widening-cast): kleine Konstante.
    const auto pos = static_cast<std::size_t>(3 + 2 * byte);
    const unsigned mask = 1u << (kStartFlag & 7);
    std::ifstream in(script_path);
    for (std::string line; std::getline(in, line);) {
        std::istringstream ls(line);
        int frame = 0;
        std::string tick, kv;
        ls >> frame >> tick;
        if (frame < start_frame) continue;
        while (ls >> kv)
            if (kv.rfind("fl=", 0) == 0 && kv.size() >= pos + 2 && (std::stoul(kv.substr(pos, 2), nullptr, 16) & mask))
                return static_cast<int>(std::stoul(tick, nullptr, 16));
    }
    return -1;
}

std::array<std::uint8_t, 512> cgram_bytes(const PpuState& s) {
    std::array<std::uint8_t, 512> out{};
    for (std::size_t i = 0; i < 256; ++i) {
        out[2 * i] = static_cast<std::uint8_t>(s.cgram[i]);
        out[2 * i + 1] = static_cast<std::uint8_t>(s.cgram[i] >> 8);
    }
    return out;
}

bool vram_defined(int frame) {
    return frame <= 386 || frame >= 507;  // 387-506: Ladebilder in der Zwangsaustastung
}

// Die Vergleiche eines Laufs.
struct TitleTallies {
    Tally regs{"Register"}, vram{"VRAM"}, cgram{"CGRAM"}, oam{"OAM"}, vfull{"VRAM ganz"};
    int half = 0;  // Bilder mit NMI mitten im Takt

    // Bild f: s ist der Stand nach dem Takt, sprites der Stand der Sprites (bei NMI mitten im Takt der vorige),
    // colors das CGRAM, wie der NMI es hinterließ.
    void add(const Oracle& o, const std::string& dir, bool has_full, int f, bool partial, const PpuState& s,
             const PpuState& sprites, const PpuState& colors) {
        const auto idx = static_cast<std::size_t>(f - o.first);
        regs.add(f, diff_regs(s.regs, o.regs.at(f)));
        if (partial) ++half;
        const auto hash = o.vram_hash.find(f);
        if (f >= kVramFrom && vram_defined(f) && !partial && hash != o.vram_hash.end())
            vram.add(f, fnv1a(s.vram) == hash->second ? "" : "Prüfsumme verschieden");
        if (f >= kCgramFrom && o.cgram.size() >= (idx + 1) * 512u)
            cgram.add(f, diff_bytes(cgram_bytes(colors).data(), o.cgram.data() + idx * 512, 512));
        if (f >= kOamFrom && o.oam.size() >= (idx + 1) * 544u)
            oam.add(f, diff_bytes(sprites.oam.data(), o.oam.data() + idx * 544, 544));
        if (has_full && vram_defined(f)) {
            char name[32];
            std::snprintf(name, sizeof name, "/f%05d_vram.bin", f);
            const auto want = read_file(dir + name);
            if (want.size() == s.vram.size()) {
                // Mitten im Takt: nur die Sprite-Zeichen ab $C000 (Stand t - 1), die Kartenebenen sind halb übertragen.
                const std::size_t from = partial ? 0xC000 : 0;
                vfull.add(f, diff_bytes(sprites.vram.data() + from, want.data() + from, want.size() - from));
            }
        }
    }

    void report(const std::string& label) const {
        if (half) std::printf("     %d Bilder mit NMI mitten im Takt: VRAM-Prüfsumme dort nicht verglichen\n", half);
        for (const Tally* t : {&regs, &vram, &cgram, &oam, &vfull}) {
            if (t->compared == 0) {  // keine Abzüge dieser Art: nicht als bestanden zählen
                std::printf("     %s, %s: nicht verglichen (keine Abzüge)\n", label.c_str(), t->what);
                continue;
            }
            std::string msg = label + ", " + t->what + ": " + std::to_string(t->compared - t->bad) + " von " +
                              std::to_string(t->compared) + " Bildern gleich (Bilder " + std::to_string(t->first) +
                              " bis " + std::to_string(t->last) + ")";
            if (t->bad) msg += ", verschieden:" + t->bad_frames();
            check(t->bad == 0, msg);
        }
        check(regs.compared > 0 && vram.compared > 0, label + ": Abzüge enthalten Register und VRAM");
    }
};

// CGRAM bei NMI mitten im Takt: Stand von t - 1 plus die ersten pending Aufträge des Takts t.
PpuState with_uploads(const PpuState& prev, const std::vector<ObjColorUpload>& ups, int pending, int& dropped) {
    PpuState mid = prev;
    for (std::size_t k = 0; k < ups.size() && k < static_cast<std::size_t>(pending); ++k)
        for (std::size_t c = 0; c < ups[k].colors.size(); ++c) {
            const auto at = static_cast<std::size_t>(ups[k].first) + c;
            if (at < mid.cgram.size())
                mid.cgram[at] = ups[k].colors[c];
            else
                ++dropped;
        }
    return mid;
}

using RngLog = std::map<std::uint32_t, std::array<std::uint16_t, 4>>;
using PassFrames = std::map<std::uint32_t, int>;

// Zufall und Bilder je Takt wie im Original (BootScene::PassInput); rng und frames müssen länger leben als scene.
void feed_oracle(BootScene& scene, const RngLog& rng, const PassFrames& frames) {
    scene.set_rng_source([&rng, &frames](std::uint32_t tick, BootScene::PassInput& in) {
        const auto it = rng.find(tick);
        if (it == rng.end()) return false;
        in.rng = it->second;
        const auto fr = frames.find(tick);
        if (fr != frames.end()) in.frames = fr->second;
        return true;
    });
}

// Ein Lauf des Titels gegen einen Abzug von title_dump.lua (dir) mit nmi.txt und passes.txt aus
// tools/mesen/title_sprite_probe.lua und dem Skript-Mitschnitt desselben Laufs (script_dir, für den Zufall). Takt für
// Takt (docs/plan.md, "Verlorene Takte"): die Szene macht je Bild einen Takt der Hauptschleife, das Original verliert
// ab dem Blitz Takte, und manche NMI fallen mitten in einen Durchlauf. nmi.txt nennt je Bild F den NMI davor: Takt t
// ($0B19), ob der Durchlauf fertig war (finalize, $D9 und $0F3C frei) und wie viele CGRAM-Aufträge er mitnahm. Bild F
// zeigt den Stand nach Takt t; bei einem NMI mitten im Takt t gelten OAM und Sprite-Zeichen von Takt t - 1 (Sprites
// gehen nur nach finalize hinaus), das CGRAM von t - 1 plus die mitgenommenen Aufträge, und das VRAM ist halb
// übertragen (nicht geprüft, gezählt). Vor jedem Takt setzt der Test Zufall und Bilder seit dem vorigen Takt auf den
// Stand des Originals (BootScene::PassInput). Nach dem Verlassen der Kartenschleife zählt die Szene Bilder.
// start_frame > 0: Start in diesem Bild (wie SOE_INPUT); die Szene bekommt den Druck vor dem Takt, in dem das Original
// Flag $495 gesetzt hat.
void compare_title_run(const std::vector<std::uint8_t>& rom, const BootData& data, const std::string& dir,
                       const std::string& script_dir, int last_frame, int start_frame, const std::string& label) {
    Oracle o;
    if (!load_oracle(dir, o)) return evermore::test::skip(label + ": keine Mesen-Abzüge in " + dir);
    const auto nmi = evermore::test::load_nmi(dir + "/nmi.txt");
    // Ohne nmi.txt (älterer Abzug) gilt ein Takt je Bild: das stimmt bis zum Blitz (Bild 1635).
    if (nmi.empty()) {
        std::printf("     %s: kein nmi.txt in %s, Vergleich nur bis Bild %d\n", label.c_str(), dir.c_str(),
                    BootScene::kSliceChecked);
        last_frame = std::min(last_frame, BootScene::kSliceChecked);
    }
    const auto rng = load_rng(script_dir + "/script.txt");
    const auto frames = load_pass_frames(dir + "/passes.txt");
    const int press_tick = start_frame > 0 ? find_press_tick(script_dir + "/script.txt", start_frame) : -1;
    if (start_frame > 0) check(press_tick > 0, label + ": Start-Flag $495 im Mitschnitt gefunden");
    const int last = std::min(o.last, last_frame);
    std::map<int, bool> full;
    for (int f : checkpoints(dir)) full[f] = true;

    BootScene scene(data, rom);
    feed_oracle(scene, rng, frames);
    const auto tick_of = [&scene] { return static_cast<int>(scene.script().r32(script::kTick)); };
    // Höchstens ein Schritt je Bild des Abzugs (die Szene verliert keine Takte) und keiner nach einem VM-Fehler: eine
    // Szene, die nicht weiterkommt, beendet den Lauf, statt endlos zu laufen.
    int steps = 0;
    const auto running = [&] { return scene.script().error.empty() && steps <= last; };
    // poll_start am Ende des Schritts, der Takt press_tick - 1 ausführt, setzt das Flag für Takt press_tick.
    const auto step = [&] {
        scene.step(tick_of() + 2 == press_tick ? BootScene::kPadStart : 0);
        ++steps;
    };
    TitleTallies tallies;
    int frame_offset = 0, dropped = 0;
    PpuState prev, mid;
    for (int f = o.first; f <= last && running(); ++f) {
        const auto ni = nmi.find(f);
        bool partial = false;
        if (ni != nmi.end() && !scene.title_done()) {
            const int t = static_cast<int>(ni->second.tick);
            while (tick_of() < t - 1 && !scene.title_done() && running()) step();
            prev = scene.state();
            while (tick_of() < t && !scene.title_done() && running()) step();
            partial = !ni->second.done;
            frame_offset = f - scene.frame();
            if (partial) mid = with_uploads(prev, scene.color_uploads(), ni->second.cgram_pending, dropped);
        } else {
            while (scene.frame() < f - frame_offset && !scene.title_faded() && running()) step();
            // Im abgeschalteten Bild beginnt schon die nächste Szene zu schreiben (mit Start in Bild 2200: TS und VRAM
            // der Namenseingabe in Bild 2219); den Stand übergibt die Szene, geprüft in test_script.cpp.
            if (scene.title_faded()) break;
        }
        if (!running()) break;
        const PpuState& s = scene.state();
        tallies.add(o, dir, full.count(f) > 0, f, partial, s, partial ? prev : s, partial ? mid : s);
    }
    check(scene.script().error.empty(),
          label + ": Skript-VM ohne Fehler" + (scene.script().error.empty() ? "" : ": " + scene.script().error));
    check(steps <= last, label + ": Szene kommt mit einem Schritt je Bild aus");
    check(dropped == 0, label + ": CGRAM-Aufträge innerhalb der 256 Farben");
    tallies.report(label);
}

}  // namespace

EVERMORE_TEST_DATA(title_boot_matches_mesen) {
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return evermore::test::skip("keine Europa-ROM");
    const BootData data = extract_boot(rom);
    check(data.logo_chr.size() == 0x1800 && data.presents_chr.size() == 0x1400, "Logo-Daten aus der ROM");
    compare_title_run(rom, data, rom_dir + "/../title/oracle", rom_dir + "/../title/script", BootScene::kLastFrame, 0,
                      "ohne Eingabe");
}

// Die Prüfpunkte des Slice-Orakels, soweit die Szene ohne Eingabe reicht (ab Prüfpunkt 16 drückt es Start).
EVERMORE_TEST_DATA(title_slice_checkpoints) {
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return evermore::test::skip("keine Europa-ROM");
    const BootData data = extract_boot(rom);
    Tally sl{"Slice-Prüfpunkt"};
    for (const SliceCheckpoint& cp : slice_checkpoints(rom_dir + "/../oracle")) {
        if (cp.frame < 1 || cp.frame > BootScene::kSliceChecked) continue;
        BootScene sc(data, rom);
        while (sc.frame() < cp.frame && sc.script().error.empty() && !sc.title_faded()) sc.step();
        const PpuState& s = sc.state();
        std::string d = sc.frame() == cp.frame ? "" : "Szene bleibt in Bild " + std::to_string(sc.frame()) + " stehen";
        const auto cg = read_file(cp.dir + "/cgram.bin"), ob = read_file(cp.dir + "/oam.bin");
        if (d.empty() && cg.size() == 512) d = diff_bytes(cgram_bytes(s).data(), cg.data(), 512);
        if (d.empty() && ob.size() == 544) d = diff_bytes(s.oam.data(), ob.data(), 544);
        if (d.empty() && vram_defined(cp.frame)) {
            const auto vr = read_file(cp.dir + "/vram.bin");
            if (vr.size() == s.vram.size()) d = diff_bytes(s.vram.data(), vr.data(), vr.size());
        }
        sl.add(cp.frame, d.empty() ? d : cp.name + ": " + d);
    }
    if (sl.compared == 0) return evermore::test::skip("keine Slice-Prüfpunkte unter " + rom_dir + "/../oracle");
    check(sl.bad == 0, "Slice-Prüfpunkte: " + std::to_string(sl.compared - sl.bad) + " von " +
                           std::to_string(sl.compared) + " gleich");
}

// Die Blitzplätze der Effektliste gegen das WRAM der Prüfpunkte: Blick, Stärke und Angriffsart ($90DC58). Verglichen
// ist jeder Platz, den das Original gerade belegt und in den auch die Szene schon einen Blitz gelegt hat (an
// Prüfpunkt 11 noch keinen: ohne die Ruckler des Mitschnitts schlägt er hier später ein). Lage, Ziel und Lebensdauer
// hängen an Zufall und Rucklern.
EVERMORE_TEST_DATA(title_bolt_slots_match_oracle) {
    constexpr std::size_t kSlotOwner = 0x10, kSlotKindOfTick = 0x26, kBoltTick = 0x14;
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return evermore::test::skip("keine Europa-ROM");
    const BootData data = extract_boot(rom);
    int dumps = 0, slots = 0, bad = 0;
    std::string first;
    for (const SliceCheckpoint& cp : slice_checkpoints(rom_dir + "/../oracle")) {
        if (cp.name.find("titel-blitz") == std::string::npos) continue;
        const auto want = read_file(cp.dir + "/wram.bin");
        if (want.size() != script::kWramSize) continue;
        ++dumps;
        BootScene sc(data, rom);
        while (sc.frame() < cp.frame && sc.script().error.empty()) sc.step();
        check(sc.script().error.empty(), cp.name + ": Skript-VM ohne Fehler: " + sc.script().error);
        const auto mine = [&sc](std::size_t at) { return sc.script().r16(static_cast<std::uint16_t>(at)); };
        for (int n = 0; n < effect_list::kSlots; ++n) {
            const std::size_t slot = effect_list::kFirst + n * std::size_t{effect_list::kSize};
            if (peek_u16(want, slot + kSlotOwner) == 0 || mine(slot + kSlotKindOfTick) != kBoltTick) continue;
            ++slots;
            for (const std::size_t at : {0x1Au, 0x28u, 0x2Au}) {
                if (mine(slot + at) == peek_u16(want, slot + at)) continue;
                if (!bad++)
                    first = evermore::format(": {} Platz {} +${:02X} ist {:X} statt {:X}", cp.name, n, at,
                                             mine(slot + at), peek_u16(want, slot + at));
            }
        }
    }
    if (dumps == 0) return evermore::test::skip("keine Prüfpunkte mit Blitzen unter " + rom_dir + "/../oracle");
    check(slots > 0 && bad == 0, evermore::format("{} Blitzplätze verglichen, {} Felder anders{}", slots, bad, first));
}

// Start in Bild 2200 bei "Press START" (Abzug .local/title/dump_start2200, Skript-Mitschnitt script_start2200): bis
// zum abgeschalteten Bild vor der Namenseingabe.
EVERMORE_TEST_DATA(title_start_matches_mesen) {
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return evermore::test::skip("keine Europa-ROM");
    const BootData data = extract_boot(rom);
    compare_title_run(rom, data, rom_dir + "/../title/dump_start2200", rom_dir + "/../title/script_start2200", 100000,
                      2200, "Start in Bild 2200");
}

namespace {

// Befehle als Text: Bild:Kommando:Parameter.
std::string sound_text(evermore::span<const SoundCommand> list) {
    std::string text;
    for (const SoundCommand& c : list) text += evermore::format(" {}:{:02X}:{:X}", c.frame, c.cmd, c.p0 | c.p1 << 8);
    return text;
}

// Tonbefehle der Titelszene gegen einen Port-Mitschnitt (docs/audio.md): Folge und Bild der Befehle ab Bild 380 bis
// vor Bild end bzw. bis zum abgeschalteten Bild, ohne was engine/audio zum Lied selbst schickt (load_port_commands).
// Zufall und verlorene Takte wie im Original (script_dir, passes wie in compare_title_run), damit die Bilder stimmen.
// start_frame > 0: START in diesem Bild wie im Mitschnitt; die Szene bekommt ihn vor dem Takt, in dem das Original
// Flag $495 gesetzt hat. shift: erwarteter Unterschied, Befehle des Mitschnitts ab Bild from kommen in der Szene um
// frames Bilder versetzt (why steht in der Ausgabe).
struct ExpectedShift {
    int from = 0, frames = 0;
    const char* why = "";
};
void compare_title_sound(const std::vector<std::uint8_t>& rom, const std::string& ports, int end,
                         const std::string& script_dir, const std::string& passes, int start_frame,
                         BootScene::TitleExit exit, const std::string& label, ExpectedShift shift = {}) {
    std::vector<SoundCommand> want = evermore::test::load_port_commands(ports, 380, end);
    if (want.empty()) return evermore::test::skip(label + ": keine Tonbefehle in " + ports);
    int shifted = 0;
    for (SoundCommand& c : want)
        if (shift.frames != 0 && c.frame >= shift.from) {
            c.frame += shift.frames;
            ++shifted;
        }
    if (shifted)
        std::printf("     %s: erwartet %d Befehle ab Bild %d um %d Bilder versetzt: %s\n", label.c_str(), shifted,
                    shift.from, shift.frames, shift.why);
    const auto rng = load_rng(script_dir + "/script.txt");
    const auto frames = load_pass_frames(passes);
    if (rng.empty() || frames.empty()) return evermore::test::skip(label + ": kein Mitschnitt in " + script_dir);
    const int press_tick = start_frame > 0 ? find_press_tick(script_dir + "/script.txt", start_frame) : -1;
    const BootData data = extract_boot(rom);
    BootScene scene(data, rom);
    feed_oracle(scene, rng, frames);
    const auto tick_of = [&scene] { return static_cast<int>(scene.script().r32(script::kTick)); };
    // Höchstens ein Schritt je Bild des Originals (die Szene verliert keine Takte): Obergrenze gegen Hänger.
    for (int steps = 0; !scene.title_faded() && steps < end && scene.script().error.empty(); ++steps)
        scene.step(tick_of() + 2 == press_tick ? BootScene::kPadStart : 0);
    check(scene.script().error.empty(),
          label + ": Skript-VM ohne Fehler" + (scene.script().error.empty() ? "" : ": " + scene.script().error));
    std::vector<SoundCommand> have;
    for (const SoundCommand& c : scene.sound().out)
        if (c.frame < end) have.push_back(c);
    check(have == want, label + ": " + std::to_string(have.size()) + " Tonbefehle mit Bild wie im Mitschnitt (" +
                            std::to_string(want.size()) + "):" + sound_text(have) +
                            (have == want ? "" : " / Mitschnitt:" + sound_text(want)));
    check(scene.title_exit() == exit && scene.sound().faded_out, label + ": Ausgang wie im Original, Musik aus");
}

}  // namespace

// Mit START gegen den Port-Mitschnitt des Slice-Orakels (.local/apu/slice/ports.txt) bis zur Namenseingabe in Bild
// 2173. Gedrückt wird im Takt, in dem der Lauf script_start2153 (START in Schritt kSceneRunStartStep, tests/support.h)
// Flag $495 setzt; das Slice-Orakel drückt einen Schritt früher, das Original setzt das Flag in beiden Läufen im
// selben Takt (die Befehle stimmen Bild für Bild). Ohne
// Eingabe (.local/apu/attract/ports.txt) bis Bild 2621, ab Bild 2622 blendet schon das Laden von Karte 49 aus. Zufall
// und verlorene Takte kommen dabei aus den Mitschnitten, damit jeder Befehl im Bild des Originals liegt.
EVERMORE_TEST_DATA(title_sound_commands_match_ports) {
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return evermore::test::skip("keine Europa-ROM");
    const std::string title = rom_dir + "/../title";
    // Die verlorenen Takte bis START sind in beiden Läufen dieselben (gleicher Kaltstart ohne Eingabe davor).
    compare_title_sound(rom, rom_dir + "/../apu/slice/ports.txt", 2173, title + "/script_start2153",
                        title + "/oracle/passes.txt", evermore::test::kSceneRunStartStep, BootScene::TitleExit::Start,
                        "mit Start");
    // Erwarteter Unterschied ohne Eingabe: das Ausblenden am Ende ($28 0, $1A, $1C in Bild 2619) kommt in der Szene
    // drei Bilder früher. Der letzte Takt ($809, HUD über CALL_ABS24b $23ED) braucht im Original diese Bilder länger,
    // ein Ruckler, und den baut die Szene nach der Entscheidung nicht nach (docs/plan.md, keine Ruckler); die
    // Bilder 2617-2621 in title_boot_matches_mesen fehlen aus demselben Grund.
    constexpr ExpectedShift kAttractLastPass{2619, -3, "letzter Takt $809 im Original 3 Bilder länger (Ruckler)"};
    compare_title_sound(rom, rom_dir + "/../apu/attract/ports.txt", 2622, title + "/script",
                        title + "/oracle/passes.txt", 0, BootScene::TitleExit::Attract, "ohne Eingabe",
                        kAttractLastPass);
}

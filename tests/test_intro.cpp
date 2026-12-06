// Vorspann (engine/scene/intro): Takt für Takt gegen den Mesen-Mitschnitt secret-of-evermore-re
// tools/mesen/intro_trace.lua (gleiche Eingaben wie das Slice-Orakel, ab dem Spielstand von Prüfpunkt 20). Je Durchlauf
// der Hauptschleife: Bild, Zähler, Läufersperre, Karte, Helligkeit, Blende, Kamera, Lied, Beben, Flags, Variablen
// $2834, die Fensterstruktur $034D, die Slotliste (Zeiger, Zustand, Weckzeit, Rufer, Figur) und die Figurenkette
// (Adresse, Lage). Mitschnitt: <rom-ordner>/../intro/trace2 oder EVERMORE_INTRO_TRACE; Startzustand: WRAM von
// Prüfpunkt 20 im Orakel.
// Die Engine baut verlorene Takte nicht nach (docs/plan.md): Prüfpunkte und Tonbefehle des Originals gehen über Bild
// und Takt je Durchlauf (PassClock) auf den Takt, in dem sie liegen, und werden dort verglichen.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "gfx/ppu_dump.h"
#include "scene/intro.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

struct TracePass {
    int frame = 0;
    std::uint32_t tick = 0;
    std::map<std::string, std::string> v;  // Schlüssel -> Text wie im Mitschnitt
};

std::vector<TracePass> load_passes(const std::filesystem::path& path) {
    std::vector<TracePass> out;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        TracePass p;
        std::string tick, kv;
        s >> p.frame >> tick;
        p.tick = static_cast<std::uint32_t>(std::stoul(tick, nullptr, 16));
        while (s >> kv) {
            const auto eq = kv.find('=');
            if (eq != std::string::npos) p.v[kv.substr(0, eq)] = kv.substr(eq + 1);
        }
        out.push_back(std::move(p));
    }
    return out;
}

// Versatz des Bebens des Originals je Takt (IntroScene::shake_source): der Durchlauf danach zeigt Kamera (bf, c1) und
// Ausschnitt (cx, cy). Nur Durchläufe, nach denen es noch bebt.
std::function<std::optional<std::array<std::uint16_t, 2>>(std::uint32_t)> trace_shake(
    const std::vector<TracePass>& trace) {
    std::map<std::uint32_t, std::array<std::uint16_t, 2>> offsets;
    for (const TracePass& p : trace) {
        const auto value = [&p](const char* k) {
            const auto it = p.v.find(k);
            return it == p.v.end() ? 0u : static_cast<unsigned>(std::stoul(it->second, nullptr, 16));
        };
        if (value("sh") != 0)
            offsets[p.tick - 1] = {static_cast<std::uint16_t>(value("cx") - value("bf")),
                                   static_cast<std::uint16_t>(value("cy") - value("c1"))};
    }
    return [offsets](std::uint32_t tick) -> std::optional<std::array<std::uint16_t, 2>> {
        const auto it = offsets.find(tick);
        if (it == offsets.end()) return std::nullopt;
        return it->second;
    };
}

std::string hex_bytes(const script::Vm& vm, std::uint32_t first, std::uint32_t last) {
    std::string out;
    for (std::uint32_t a = first; a <= last; ++a) out += std::format("{:02X}", vm.mem[a]);
    return out;
}

// Dieselbe Sicht wie intro_trace.lua, aus dem Zustand der Szene.
std::map<std::string, std::string> engine_view(const IntroScene& s) {
    const script::Vm& vm = s.script();
    const auto w = [&](std::uint16_t a) { return std::format("{:04X}", vm.r16(a)); };
    std::map<std::string, std::string> m = {{"g", w(0x1438)},
                                            {"m", w(0x0ADB)},
                                            {"b", std::format("{:02X}", vm.mem[0x0106])},
                                            {"fd", w(0x0B83)},
                                            {"tx", w(0x242B)},
                                            {"ty", w(0x242D)},
                                            {"sp", w(0x242F)},
                                            {"bf", w(0xBF)},
                                            {"c1", w(0xC1)},
                                            {"cx", w(0x59)},
                                            {"cy", w(0x5B)},
                                            {"fr", w(0x0F3A)},
                                            {"so", w(0x0E4D)},
                                            {"sh", w(script::kShakeOn)},
                                            {"fl", hex_bytes(vm, 0x22E9, 0x2300)},
                                            {"vb", hex_bytes(vm, 0x2834, 0x2873)},
                                            {"tw", hex_bytes(vm, 0x034D, 0x0378)}};
    std::string list;
    for (int i = 0; i < 40; ++i) {
        const std::uint16_t sl = vm.r16(static_cast<std::uint16_t>(script::kList + 2 * i));
        if (!sl) break;
        list += std::format("{}{:04X}:{:02X}{:04X}/{:X}/{:04X}{:04X}/{:X}/{:X}", list.empty() ? "" : ",", sl,
                            vm.mem[sl + 2u], vm.r16(sl), vm.r16(sl + 3u), vm.r16(sl + 7u), vm.r16(sl + 5u),
                            vm.r16(sl + 11u), vm.r16(sl + 13u));
    }
    m["list"] = list;
    std::string ent;
    for (const std::uint16_t f : s.figures())
        ent += std::format("{}{:04X}:{:04X}/{:04X}", ent.empty() ? "" : ",", f, vm.r16(f + 0x1Au), vm.r16(f + 0x1Cu));
    m["ent"] = ent;
    // Ganze Figurenfelder wie im Mitschnitt: x/y/+$3C/+$06 (24 Bit)/+$09 (24 Bit)/+$10/+$12/+$22.
    std::string fig;
    const auto r24 = [&vm](std::uint16_t a) { return vm.r16(a) | vm.mem[a + 2u] << 16; };
    for (const std::uint16_t f : s.figures())
        fig += std::format("{}{:04X}:{:04X}/{:04X}/{:04X}/{:06X}/{:06X}/{:04X}/{:04X}/{:04X}", fig.empty() ? "" : ",",
                           f, vm.r16(f + 0x1Au), vm.r16(f + 0x1Cu), vm.r16(f + 0x3Cu), r24(script::u16(f + 6)),
                           r24(script::u16(f + 9)), vm.r16(f + 0x10u), vm.r16(f + 0x12u), vm.r16(f + 0x22u));
    m["fig"] = fig;
    return m;
}

// Figurenkette des Mitschnitts nur mit Adresse und Lage (die übrigen Felder führt die Figuren-Engine).
std::string trace_figures(const std::string& ent) {
    std::string out;
    std::istringstream s(ent);
    for (std::string e; std::getline(s, e, ',');) out += (out.empty() ? "" : ",") + e.substr(0, 14);
    return out;
}

// Felder, die verglichen werden, mit Namen für die Meldung.
constexpr const char* kKeys[] = {"g",  "m",  "b",  "fd", "tx", "ty", "sp", "bf",   "c1", "cx",
                                 "cy", "fr", "so", "sh", "fl", "vb", "tw", "list", "ent"};

struct Tally {
    int passes = 0, equal = 0, figures_equal = 0;
    int shake_tolerated = 0;  // Durchläufe mit Beben, deren Ausschnitt nur im Zufallsversatz abweicht
    int first_map_passes = 0, first_map_figures_equal = 0;  // Karte 49: dort sind die Figurenfelder Pflicht
    std::string first_figures;                              // erster Durchlauf mit anderen Figurenfeldern
    std::map<std::string, int> bad;
    std::string first;
    bool detail = false;  // beim ersten abweichenden Durchlauf alle Felder melden
};

// Benannte Ausnahme: beim Beben ($C3 != 0) zieht das Spiel den Versatz $C5/$C7 aus dem Zufall ($9098AA). Den Zufall
// verbraucht das Original auch in seiner Leerlaufschleife ($8F97C8 nach $808FED: Wegsuche der Steuerblöcke, bis der
// Bildzähler $0100 weiterspringt), also abhängig von der CPU-Zeit; das baut die Engine nicht nach (docs/plan.md,
// verlorene Takte). Nur wenn beide in diesem Durchlauf beben (Schlüssel sh, strikt verglichen), gilt der Ausschnitt
// cx/cy als gleich, wenn die Kamera bf/c1 gleich ist (strikt verglichen) und beide Versätze im Ausschlag $2409/$240B
// liegen. Ein Mitschnitt ohne sh kennt das Beben des Originals nicht: dann keine Ausnahme.
bool shake_only(const IntroScene& scene, const TracePass& t, const std::map<std::string, std::string>& e,
                const std::string& k) {
    const script::Vm& vm = scene.script();
    if (vm.r16(script::kShakeOn) == 0 || (k != "cx" && k != "cy")) return false;
    if (const auto sh = t.v.find("sh"); sh == t.v.end() || sh->second != e.at("sh")) return false;
    const std::string base = k == "cx" ? "bf" : "c1";
    const auto it = t.v.find(base);
    if (it == t.v.end()) return false;
    const auto value = [](const std::string& h) { return static_cast<std::uint16_t>(std::stoul(h, nullptr, 16)); };
    const int amount = vm.r16(static_cast<std::uint16_t>(script::kShakeAmount + (k == "cx" ? 0 : 2)));
    const auto within = [amount](std::uint16_t view, std::uint16_t cam) {
        return std::abs(static_cast<std::int16_t>(view - cam)) <= amount;
    };
    return within(value(e.at(k)), value(e.at(base))) && within(value(t.v.at(k)), value(it->second));
}

void compare_pass(const IntroScene& scene, const TracePass& t, Tally& tally) {
    ++tally.passes;
    const auto e = engine_view(scene);
    bool same = true, shaken = false;
    for (const char* k : kKeys) {
        const auto it = t.v.find(k);
        if (it == t.v.end()) continue;
        const std::string want = std::string(k) == "ent" ? trace_figures(it->second) : it->second;
        if (e.at(k) == want) continue;
        if (shake_only(scene, t, e, k)) {
            shaken = true;
            continue;
        }
        if (same && tally.first.empty())
            tally.first = std::format("Takt {:X} (Bild {}, Szene {}):", t.tick, t.frame, scene.frame());
        if (same && tally.first.back() == ':') tally.detail = true;
        same = false;
        ++tally.bad[k];
        if (tally.detail)
            tally.first += std::format("\n       {} = {}\n       {}   {} (Original)", k, e.at(k), k, want);
    }
    tally.detail = false;
    tally.equal += same;
    tally.shake_tolerated += same && shaken;
    if (const auto it = t.v.find("ent"); it != t.v.end()) {
        const bool figs = e.at("fig") == it->second;
        tally.figures_equal += figs;
        if (const auto m = t.v.find("m"); m != t.v.end() && m->second == std::format("{:04X}", IntroScene::kFirstMap)) {
            ++tally.first_map_passes;
            tally.first_map_figures_equal += figs;
        }
        if (!figs && tally.first_figures.empty())
            tally.first_figures = std::format("Takt {:X} (Bild {}):\n       {}\n       {} (Original)", t.tick, t.frame,
                                              e.at("fig"), it->second);
    }
}

// Mitschnitt des Vorspanns (passes.txt) und seine Uhr; false ohne Mitschnitt.
bool load_trace(const std::string& rom_dir, std::vector<TracePass>& trace, evermore::test::PassClock& clock) {
    const auto dir = evermore::test::intro_trace_dir(rom_dir);
    if (!evermore::test::require_dump(dir / "passes.txt", "Vorspann-Mitschnitt")) return false;
    trace = load_passes(dir / "passes.txt");
    clock = evermore::test::PassClock::from_passes(dir / "passes.txt");
    return !trace.empty();
}

// Führt die Szene Takt für Takt dorthin, wo das Original ein Bild zeigt: on_pass gehört dem Läufer (extra wird
// weitergereicht), clock ist die Uhr des Laufs der Engine.
class TickRunner {
public:
    explicit TickRunner(IntroScene& scene, std::function<void(const IntroScene&)> extra = {}) : scene_(scene) {
        scene_.on_pass = [this, extra](const IntroScene& s) {
            const std::uint32_t t = s.script().r32(script::kTick);
            clock.add(s.frame(), t);
            begun_[t] = s.frame();
            last_ = t;
            if (want_ && t == *want_ + 1 && !shot_) shot_ = s.ppu();  // Bild nach dem gewünschten Takt
            if (extra) extra(s);
        };
    }
    // Bild der Szene at.frames_after Bilder nach dem Beginn von Takt at.tick, höchstens bis zum nächsten Durchlauf
    // (danach hat das Original nur noch Takte verloren). Ohne verlorene Takte braucht die Engine dafür höchstens so
    // viele Bilder wie das Original bis frame. Leer, wenn out steht, sonst der Grund.
    std::string view(const evermore::test::PassClock::At& at, int frame, PpuState& out) {
        want_ = at.tick;
        shot_.reset();
        const auto ready = [&] {
            const auto it = begun_.find(at.tick);
            return shot_ || (it != begun_.end() && scene_.frame() >= it->second + at.frames_after);
        };
        while (!ready() && scene_.script().error.empty() && scene_.frame() <= frame) scene_.step();
        if (!scene_.script().error.empty()) return "VM-Fehler: " + scene_.script().error;
        if (!ready())
            return std::format("Takt {:X} bis Bild {} nicht erreicht (Engine Bild {})", at.tick, frame, scene_.frame());
        out = shot_ ? *shot_ : scene_.ppu();
        return "";
    }
    std::uint32_t last_tick() const { return last_; }
    evermore::test::PassClock clock;

private:
    IntroScene& scene_;
    std::map<std::uint32_t, int> begun_;  // Takt -> Bild der Engine, in dem er begann
    std::uint32_t last_ = 0;
    std::optional<std::uint32_t> want_;
    std::optional<PpuState> shot_;
};

}  // namespace

namespace {
// Prüfpunkte des Orakels im Vorspann (docs/slice.md), über den Namen.
constexpr const char* kCheckpoints[] = {"21-vorspann-podunk-usa",
                                        "22-vorspann-herbst-1965",
                                        "23-vorspann-podunk-einblenden",
                                        "24-vorspann-podunk-totale",
                                        "25-vorspann-podunk-schwenk",
                                        "26-vorspann-experiment",
                                        "27-vorspann-villa-schwenk",
                                        "28-vorspann-villa-schwenk-mitte",
                                        "29-vorspann-professor-rede",
                                        "30-vorspann-professor-knopf",
                                        "31-vorspann-professor-panne",
                                        "32-vorspann-explosion",
                                        "33-vorspann-blitz",
                                        "34-vorspann-30-jahre",
                                        "35-vorspann-kino-einblenden",
                                        "36-vorspann-kino",
                                        "37-vorspann-kino-klassiker",
                                        "38-vorspann-kino-lieblingsszene",
                                        "39-vorspann-kino-gartenschlauch",
                                        "40-vorspann-wohin-kumpel",
                                        "41-vorspann-hund-jagt-katze",
                                        "42-vorspann-warte-auf-mich",
                                        "43-vorspann-villa-garten",
                                        "44-vorspann-wo-ist-er-hin",
                                        "45-vorspann-eingang-offen",
                                        "46-vorspann-mal-nachsehen",
                                        "47-vorspann-da-bist-du",
                                        "48-vorspann-wohin-gehst-du",
                                        "49-vorspann-mumie",
                                        "50-vorspann-wandpaneel",
                                        "51-vorspann-geheimeingang",
                                        "52-vorspann-labor",
                                        "53-vorspann-plasma-antrieb",
                                        "54-vorspann-ob-er-geht",
                                        "55-vorspann-raus-hier",
                                        "56-vorspann-teleport",
                                        "57-vorspann-teleport-blitz",
                                        "58-vorspann-ankunft",
                                        "59-vorspann-was-haben-wir-hier",
                                        "60-vorspann-eindringling",
                                        "61-vorspann-wer-bist-du",
                                        "62-vorspann-nicht-wichtig",
                                        "63-vorspann-roboter-einmischen",
                                        "64-vorspann-komm-mit",
                                        "65-vorspann-carltron",
                                        "66-vorspann-niemand",
                                        "67-vorspann-weiterarbeiten",
                                        "68-vorspann-nach-ihnen",
                                        "69-vorspann-korridor",
                                        "70-vorspann-allein",
                                        "71-vorspann-und-jetzt",
                                        "72-erste-spielbare-karte"};

int oracle_frame(const std::filesystem::path& dir) {
    std::ifstream in(dir / "state.json");
    const std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto p = s.find("\"frame\":");
    return p == std::string::npos ? -1 : std::stoi(s.substr(p + 8));
}

// Das ganze CGRAM, auch die OBJ-Farben (ihre Zeilen lädt zum Teil der Kartenlader, $90D043). An jedem Prüfpunkt
// Pflicht, auch an denen aus kBgOpen.
std::string compare_cgram(const PpuState& got, const PpuState& want) {
    std::size_t bad = 0, first = got.cgram.size();
    for (std::size_t i = 0; i < got.cgram.size(); ++i) {
        if (got.cgram[i] == want.cgram[i]) continue;
        if (!bad++) first = i;
    }
    if (!bad) return "";
    return std::format(" CGRAM {} Farben anders (ab {}: {:04X} statt {:04X})", bad, first, got.cgram[first],
                       want.cgram[first]);
}

// BG-Seite am Prüfpunkt: Tilemaps BG1-BG3, BG-Zeichen, Helligkeit, Schirme, Scrollwerte BG1/BG2.
std::string compare_bg(const PpuState& got, const PpuState& want) {
    std::string out;
    const auto bytes = [&](const char* what, std::size_t from, std::size_t to) {
        int bad = 0;
        for (std::size_t a = from; a < to; ++a) bad += got.vram[a] != want.vram[a];
        std::size_t first = to;
        for (std::size_t a = from; a < to && first == to; ++a)
            if (got.vram[a] != want.vram[a]) first = a;
        if (bad) out += std::format(" {} {} Byte anders (ab ${:04X})", what, bad, first);
    };
    bytes("Tilemaps BG1/BG2", 0, 0x1000);
    bytes("Tilemap BG3", 0x1000, 0x1800);
    bytes("Fensterkacheln", 0x1800, 0x4000);
    bytes("BG-Zeichen", 0x4000, 0xC000);
    const PpuRegs& g = got.regs;
    const PpuRegs& w = want.regs;
    if (g.inidisp != w.inidisp) out += std::format(" INIDISP {:02X} statt {:02X}", g.inidisp, w.inidisp);
    if (g.tm != w.tm) out += std::format(" TM {:02X} statt {:02X}", g.tm, w.tm);
    for (std::size_t i = 0; i < 3; ++i)
        if (g.hofs[i] != w.hofs[i] || g.vofs[i] != w.vofs[i])
            out += std::format(" BG{} {}/{} statt {}/{}", i + 1, g.hofs[i], g.vofs[i], w.hofs[i], w.vofs[i]);
    return out;
}
}  // namespace

namespace {
// OBJ-Seite am Prüfpunkt: Sprite-Zeichen $C000-$FFFF und OAM (die OBJ-Farben prüft compare_bg mit dem ganzen CGRAM).
std::string compare_obj(const PpuState& got, const PpuState& want) {
    std::string out;
    const auto part = [&out](const char* what, const auto& g, const auto& w, std::size_t from) {
        std::size_t bad = 0, first = g.size();
        for (std::size_t i = from; i < g.size(); ++i) {
            if (g[i] == w[i]) continue;
            if (!bad++) first = i;
        }
        if (bad) out += std::format(" {} {} anders (ab ${:04X})", what, bad, first);
    };
    part("Sprite-Zeichen", got.vram, want.vram, 0xC000);
    part("OAM", got.oam, want.oam, 0);
    return out;
}

// Zufall beim Eintritt in den Blitzdurchlauf $90DE81 je Takt (secret-of-evermore-re tools/mesen/intro_bolt_rng.lua,
// rng.txt: "<bild> <takt hex> <4 Wörter hex>").
using BoltRng = std::map<std::uint32_t, std::array<std::uint16_t, 4>>;
BoltRng load_bolt_rng(const std::filesystem::path& path) {
    BoltRng out;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        int frame = 0;
        std::uint32_t tick = 0;
        std::array<std::uint16_t, 4> w{};
        if (s >> frame >> std::hex >> tick >> w[0] >> w[1] >> w[2] >> w[3]) out[tick] = w;
    }
    return out;
}

// Startzustand: Abzug von Prüfpunkt 20 (Name eingegeben), WRAM 128 KiB und VRAM 64 KiB.
bool read_start(const std::filesystem::path& oracle, std::vector<std::uint8_t>& wram, PpuState& before) {
    const auto dir = oracle / "20-name-junge-eingegeben";
    bool still = false;
    std::string err;
    return evermore::test::read_file(dir / "wram.bin", wram) && wram.size() == 0x20000 &&
           load_oracle_checkpoint(dir.wstring(), before, still, err);
}

// Kommandos an den Soundtreiber gegen das Port-Protokoll des Slice-Laufs (tools/mesen/apu_slice.lua, ports.txt:
// Port 0-3 je Kommando, Port 3 zuletzt), im Takt des Originals (Bild über trace in den Takt, Bild der Engine über run),
// bis zum letzten Takt der Szene. Lieder startet der Ablauf (song()): $0E und die zwei Kommandos des Laders davor
// ($8C85E7: $1C, $1A) sowie $02 und $06 nach dem Hochladen zählen nicht.
void compare_sounds(const std::string& rom_dir, const IntroScene& scene, const evermore::test::PassClock& trace,
                    const evermore::test::PassClock& run, std::uint32_t last_tick) {
    const auto file =
        evermore::test::dump_dir(rom_dir, "EVERMORE_APU_SLICE", std::filesystem::path("apu") / "slice") / "ports.txt";
    std::ifstream in(file);
    if (!in) return skip("kein Port-Protokoll unter " + file.string());
    struct Cmd {
        std::uint32_t tick;
        int cmd, p0, p1;
    };
    std::vector<Cmd> want;
    int port[4] = {};
    for (std::string line; std::getline(in, line);) {
        int frame = 0, p = 0, value = 0;
        if (std::sscanf(line.c_str(), "frame=%d port=%d value=%d", &frame, &p, &value) != 3 || p < 0 || p > 3) continue;
        port[p] = value;
        evermore::test::PassClock::At at;
        // Nach dem Bild des letzten Durchlaufs (Takt last_tick) liegt Spiel, das der Mitschnitt nicht mehr zählt.
        if (p != 3 || !trace.at(frame, at) || at.tick > last_tick || (at.tick == last_tick && at.frames_after > 0))
            continue;
        if (value == 0x0E) {
            for (int k = 0; k < 2 && !want.empty() && want.back().tick == at.tick; ++k) want.pop_back();
            continue;
        }
        if (value == 0x02 || value == 0x06) continue;
        want.push_back({at.tick, value, port[0], port[1]});
    }
    std::vector<Cmd> got;
    for (const SoundCommand& c : scene.apu_commands()) {
        evermore::test::PassClock::At at;
        if (run.at(c.frame, at) && (at.tick < last_tick || (at.tick == last_tick && at.frames_after == 0)))
            got.push_back({at.tick, c.cmd, c.p0, c.p1});
    }
    std::size_t same = 0;
    while (same < want.size() && same < got.size() && want[same].tick == got[same].tick &&
           want[same].cmd == got[same].cmd && want[same].p0 == got[same].p0 && want[same].p1 == got[same].p1)
        ++same;
    std::string diff;
    if (same < std::max(want.size(), got.size())) {
        const auto show = [](const std::vector<Cmd>& v, std::size_t i) {
            return i < v.size() ? std::format("Takt {:X} ${:02X} {:02X} {:02X}", v[i].tick, v[i].cmd, v[i].p0, v[i].p1)
                                : std::string("keins");
        };
        diff = ", erstes anderes: " + show(got, same) + " statt " + show(want, same);
    }
    check(same == want.size() && same == got.size(),
          std::format("Ton-Kommandos bis Takt {:X}: {} von {} gleich{}", last_tick, same, want.size(), diff));
}

// Karten des Vorspanns vor dem Spieltakt lesen, wie GameData es tut.
std::map<int, Room> read_intro_rooms(const std::vector<std::uint8_t>& rom) {
    std::map<int, Room> rooms;
    for (const int map : IntroScene::kMaps) rooms.emplace(map, read_room(rom, map));
    return rooms;
}

IntroScene::RoomLookup lookup(const std::map<int, Room>& rooms) {
    return [&rooms](int map) -> const Room* {
        const auto it = rooms.find(map);
        return it == rooms.end() ? nullptr : &it->second;
    };
}
}  // namespace

// Liedwechsel in der Uhr (tests/support.h): bei abgeschaltetem NMI zeigt das Original das Bild vom MUSIC-Befehl, so
// Prüfpunkt 58 (Takt $3518: MUSIC in Bild 15225, nächster Befehl in Bild 15309, nächster Durchlauf in Bild 15311).
EVERMORE_TEST(intro_clock_song_load) {
    evermore::test::PassClock clock;
    clock.add(15225, 0x3518);
    clock.add(15311, 0x3519);
    check(!clock.knows_song_loads(), "ohne ops.txt kennt die Uhr keine Liedwechsel");
    clock.add_song_load(0x3518, 15225, 15309);
    evermore::test::PassClock::At held, after, next;
    check(clock.at(15265, held) && held.tick == 0x3518 && held.frames_after == 0 && clock.at(15310, after) &&
              after.tick == 0x3518 && after.frames_after == 1 && clock.at(15312, next) && next.tick == 0x3519 &&
              next.frames_after == 1,
          "Ladebilder zählen nicht: das Bild steht beim MUSIC-Befehl, danach läuft der Durchlauf weiter");
}

EVERMORE_TEST_DATA(intro_bg_matches_oracle) {
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    std::vector<std::uint8_t> wram;
    PpuState before;
    if (!read_start(oracle, wram, before)) return skip("kein WRAM/VRAM von Prüfpunkt 20 unter " + oracle.string());
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    std::vector<TracePass> trace;
    evermore::test::PassClock clock;
    if (!load_trace(rom_dir, trace, clock)) return;
    const std::map<int, Room> rooms = read_intro_rooms(rom);
    IntroScene scene(rom, lookup(rooms), wram, before);
    scene.shake_source = trace_shake(trace);  // Tilemaps der Zeile 3 auf Karte 70 hängen am Beben ab Bild 15425
    TickRunner runner(scene);
    int equal = 0, checked = 0;
    for (const char* name : kCheckpoints) {
        const auto dir = oracle / name;
        const int f = oracle_frame(dir);
        PpuState want, got;
        bool still = false;
        std::string err;
        evermore::test::PassClock::At at;
        if (f < 0 || !load_oracle_checkpoint(dir.wstring(), want, still, err))
            continue;  // Prüfpunkt fehlt: übersprungen
        if (std::atoi(name) == evermore::test::kSongLoadCheckpoint && !clock.knows_song_loads()) {
            skip(std::string(name) + ": liegt in einem Liedwechsel, ops.txt neben passes.txt fehlt");
            continue;
        }
        if (!clock.at(f, at)) {
            check(false, std::format("{} (Bild {}): vor dem ersten Durchlauf des Mitschnitts", name, f));
            continue;
        }
        if (const std::string why = runner.view(at, f, got); !why.empty()) {
            check(false, std::format("{} (Bild {}): {}", name, f, why));
            break;
        }
        visit(name, got, want);
    }
}
}  // namespace

namespace {
// Ohne den Zufall des Originals hängt an 59 bis 68 die Zeile 3 der Tilemaps BG1/BG2 am eigenen Beben (welche Spalten
// das Streaming schreibt): diese Bytes zählen dann nicht.
void ignore_shake_row(int checkpoint, const PpuState& want, PpuState& got) {
    constexpr int kFirst = 59, kLast = 68;
    constexpr std::size_t kRowBytes = 0x40;
    if (checkpoint < kFirst || checkpoint > kLast) return;
    for (const std::size_t row : {std::size_t{0x00C0}, std::size_t{0x08C0}})
        std::copy_n(want.vram.begin() + row, kRowBytes, got.vram.begin() + row);
}
}  // namespace

EVERMORE_TEST_DATA(intro_bg_matches_oracle) {
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    std::vector<std::uint8_t> wram;
    PpuState before;
    if (!read_start(oracle, wram, before)) return skip("kein WRAM/VRAM von Prüfpunkt 20 unter " + oracle.string());
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    std::vector<TracePass> trace;
    evermore::test::PassClock clock;
    if (!load_trace(rom_dir, trace, clock)) return;
    // Zeile 3 der Tilemaps auf Karte 70 hängt über das Beben ab Bild 15425 am Zufall der Leerlaufschleife.
    const BoltRng rng = intro_bolt_rng(rom_dir);
    const std::map<int, Room> rooms = read_intro_rooms(rom);
    IntroScene scene(rom, lookup(rooms), wram, before);
    if (!rng.empty()) feed_bolt_rng(scene, rng);
    TickRunner runner(scene);
    int equal = 0, checked = 0;
    each_checkpoint(oracle, clock, runner, [&](const char* name, const PpuState& got, const PpuState& want) {
        const std::string colors = compare_cgram(got, want);
        check(colors.empty(), std::format("{}: {}", name, colors.empty() ? "CGRAM gleich" : colors));
        PpuState seen = got;
        if (rng.empty()) ignore_shake_row(std::atoi(name), want, seen);
        const std::string diff = compare_bg(seen, want);
        ++checked;
        equal += diff.empty();
        check(diff.empty(), std::format("{} (Bild {}): BG-Seite{}", name, f, diff.empty() ? " gleich" : diff));
    }
    if (checked == 0) return skip("keine Vorspann-Prüfpunkte unter " + oracle.string());
    if (rng.empty()) return skip("kein intro/bolts/rng.txt: Zeile 3 der Tilemaps an 59 bis 68 nicht geprüft");
    evermore::test::progress("intro_checkpoints_bg", equal, std::size(kCheckpoints));
}

EVERMORE_TEST_DATA(intro_matches_mesen_trace) {
    std::vector<TracePass> trace;
    evermore::test::PassClock trace_clock;
    if (!load_trace(rom_dir, trace, trace_clock)) return;
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    std::vector<std::uint8_t> wram;
    PpuState before;
    if (!read_start(oracle, wram, before)) return skip("kein WRAM/VRAM von Prüfpunkt 20 unter " + oracle.string());
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    std::map<std::uint32_t, std::size_t> by_tick;
    for (std::size_t i = 0; i < trace.size(); ++i) by_tick.emplace(trace[i].tick, i);

    const std::map<int, Room> rooms = read_intro_rooms(rom);
    IntroScene scene(rom, lookup(rooms), wram, before);
    Tally tally;
    TickRunner runner(scene, [&](const IntroScene& s) {
        const auto it = by_tick.find(s.script().r32(script::kTick));
        if (it != by_tick.end()) compare_pass(s, trace[it->second], tally);
    });
    const std::uint32_t last_trace_tick = trace.back().tick;
    // Ohne verlorene Takte braucht die Engine für jeden Takt höchstens so viele Bilder wie das Original.
    while (runner.last_tick() < last_trace_tick && scene.frame() < trace.back().frame && scene.script().error.empty() &&
           tally.first.empty())
        scene.step();
    // Ein Befehl ohne Nachbau beendet den Vergleich: bis dorthin muss alles gleich sein, der Rest zählt über
    // progress() als offen. Jeder andere VM-Fehler ist ein Fehler.
    const std::string& err = scene.script().error;
    const bool open_op = err.find("ohne Nachbau") != std::string::npos;
    check(err.empty() || open_op, "VM ohne Fehler: " + err);
    if (open_op) std::printf("     Nachbau endet hier: %s\n", err.c_str());
    std::string bad;
    for (const auto& [k, n] : tally.bad) bad += std::format(" {}:{}", k, n);
    check(tally.first.empty(),
          std::format("{} von {} Durchläufen gleich, bis Takt {:X} (Bild {} der Engine){}{}", tally.equal, tally.passes,
                      runner.last_tick(), scene.frame(), tally.first.empty() ? "" : ": " + tally.first, bad));
    evermore::test::progress("intro_passes", tally.equal, static_cast<long long>(trace.size()));
    evermore::test::progress("intro_passes_figures", tally.figures_equal, static_cast<long long>(trace.size()));
    check(tally.first_map_passes > 0 && tally.first_map_figures_equal == tally.first_map_passes,
          std::format("Figurenfelder auf Karte {}: {} von {} Durchläufen gleich", IntroScene::kFirstMap,
                      tally.first_map_figures_equal, tally.first_map_passes));
    if (!tally.first_figures.empty())
        std::printf("     Figurenfelder zuerst anders: %s\n", tally.first_figures.c_str());
    if (tally.shake_tolerated > 0)
        std::printf("     davon %d Durchläufe mit Beben, Ausschnitt nur im Zufallsversatz anders (Leerlauf $8F97C8)\n",
                    tally.shake_tolerated);
    compare_sounds(rom_dir, scene, trace_clock, runner.clock, runner.last_tick());
}

// Neues Spiel, Lader von Karte 49 und die ersten Durchläufe: Bereiche des WRAM mit Figuren, Gruppe, Paletten und
// Zufall gegen Abzüge des Originals am Anfang eines Durchlaufs (secret-of-evermore-re tools/mesen/intro_wram_dump.lua,
// Dateien pass_<bild>_<takt>.bin unter <rom-ordner>/../intro/wram1 oder EVERMORE_INTRO_WRAM).
namespace {
struct WramRange {
    const char* what;
    std::size_t from, to;  // halboffen
};
constexpr WramRange kWramRanges[] = {{"Zufall $0133", 0x0133, 0x013B},
                                     {"Gruppensätze $0A26", 0x0A26, 0x0ABA},
                                     {"Figurenzähler $1072", 0x1072, 0x1080},
                                     {"Palettenmerker $127A", 0x127A, 0x128A},
                                     {"Steuerblöcke $3BC7", 0x3BC7, 0x3D81},
                                     {"Listen und Nebenfiguren $3D81", 0x3D81, 0x4E89},
                                     {"Junge $4E89", 0x4E89, 0x4F37},
                                     {"Hund $4F37", 0x4F37, 0x4FE5},
                                     {"OBJ-Palettenpuffer $6287", 0x6287, 0x6387}};
// Offen, mit Grund (scene/party.h): Werte nach Stufe und Ausrüstung ($8F8388, $8F855D) baut das neue Spiel nicht nach;
// mit dem Abzug als Start stehen dort die alten Werte, die Kopie aus der ROM überschreibt sie mit 0.
constexpr WramRange kWramOpen[] = {{"Werte des Jungen", 0x0A3F, 0x0A45}, {"Werte des Hundes", 0x0A89, 0x0A8F}};

// strict: jede Abweichung ist ein Fehler; sonst nur gemeldet. Rückgabe: gleiche Bereiche.
int compare_wram(const std::string& at, std::span<const std::uint8_t> got, std::span<const std::uint8_t> want,
                 bool strict) {
    int same = 0;
    const auto open = [](std::size_t a) {
        return std::any_of(std::begin(kWramOpen), std::end(kWramOpen),
                           [a](const WramRange& o) { return a >= o.from && a < o.to; });
    };
    for (const WramRange& r : kWramRanges) {
        std::string diff;
        int bad = 0;
        for (std::size_t a = r.from; a < r.to; ++a) {
            if (got[a] == want[a] || open(a)) continue;
            if (++bad <= 8) diff += std::format(" ${:04X}={:02X}/{:02X}", a, got[a], want[a]);
        }
        const std::string line = std::format("{} {}: {} Byte anders (Engine/Original){}", at, r.what, bad, diff);
        same += bad == 0;
        if (strict)
            check(bad == 0, line);
        else if (bad != 0)
            std::printf("     offen: %s\n", line.c_str());
    }
    return same;
}
}  // namespace

EVERMORE_TEST_DATA(intro_start_passes_wram) {
    const auto dir = evermore::test::dump_dir(rom_dir, "EVERMORE_INTRO_WRAM", std::filesystem::path("intro") / "wram1");
    struct Dump {
        const char* file;
        std::uint32_t tick;
    };
    constexpr Dump kDumps[] = {
        {"pass_2647_063C.bin", 0x63C}, {"pass_2734_063D.bin", 0x63D}, {"pass_2735_063E.bin", 0x63E}};
    std::map<std::uint32_t, std::vector<std::uint8_t>> want;
    for (const Dump& d : kDumps)
        if (std::vector<std::uint8_t> w; evermore::test::read_file(dir / d.file, w) && w.size() == 0x20000)
            want.emplace(d.tick, std::move(w));
    if (want.empty()) return skip("keine WRAM-Abzüge der ersten Vorspann-Durchläufe unter " + dir.string());
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    std::vector<std::uint8_t> wram;
    PpuState before;
    if (!read_start(oracle, wram, before)) return skip("kein WRAM/VRAM von Prüfpunkt 20 unter " + oracle.string());
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const std::map<int, Room> rooms = read_intro_rooms(rom);
    IntroScene scene(rom, lookup(rooms), wram, before);
    std::map<std::uint32_t, std::vector<std::uint8_t>> got;
    scene.on_pass = [&](const IntroScene& s) {
        const std::uint32_t t = s.script().r32(script::kTick);
        if (want.contains(t)) got[t].assign(s.script().mem.begin(), s.script().mem.end());
    };
    for (int i = 0; i < 400 && got.size() < want.size() && scene.script().error.empty(); ++i) scene.step();
    // Pflicht ist der erste Durchlauf. Danach offen: Zufall und Verzugszähler (das Original verliert beim Laden des
    // Lieds 85 Bilder, die Engine nicht, docs/plan.md), die Spur des Hundes ($8FA784 aus $8FC279) und Felder +$18/+$84
    // der Nebenfiguren; die Figurenfelder des Mitschnitts prüft intro_matches_mesen_trace.
    int same = 0;
    for (const auto& [tick, w] : want) {
        const auto it = got.find(tick);
        if (it == got.end()) {
            check(false, std::format("Takt {:X} erreicht: {}", tick, scene.script().error));
            continue;
        }
        same += compare_wram(std::format("Takt {:X}", tick), it->second, w, tick == want.begin()->first);
    }
    evermore::test::progress("intro_start_passes_wram_ranges", same,
                             static_cast<long long>(want.size() * std::size(kWramRanges)));
}

// Wie im Ablauf: der Vorspann beginnt ohne den WRAM-Abzug (IntroScene::start_memory), nur mit dem Bild der
// Namenseingabe. Bis zum ersten Kartenwechsel (Prüfpunkte 21-26, Texttafeln und Untertitel auf BG3) darf das nichts
// ändern; danach erbt der Lader Bank $7F, die Streaming-Puffer und Zeile 7 des Palettenpuffers aus dem WRAM (offen,
// zählt über progress).
EVERMORE_TEST_DATA(intro_bg_without_wram) {
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    std::vector<std::uint8_t> wram;
    PpuState before;
    if (!read_start(oracle, wram, before)) return skip("kein WRAM/VRAM von Prüfpunkt 20 unter " + oracle.string());
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const std::map<int, Room> rooms = read_intro_rooms(rom);
    std::vector<TracePass> trace;
    evermore::test::PassClock clock;
    if (!load_trace(rom_dir, trace, clock)) return;
    // Der Durchlaufzähler $0B19 stammt aus Titel und Namenseingabe; wie im Original, damit die Takte zur Uhr passen.
    std::vector<std::uint8_t> memory = IntroScene::start_memory(false);
    const std::uint32_t before_first = trace.front().tick - 1;
    for (std::uint32_t i = 0; i < 4; ++i)
        memory[script::kTick + i] = static_cast<std::uint8_t>(before_first >> (8 * i));
    IntroScene scene(rom, lookup(rooms), memory, before);
    TickRunner runner(scene);
    int equal = 0;
    each_checkpoint(oracle, clock, runner, [&](const char* name, const PpuState& got, const PpuState& want) {
        const std::string diff = compare_bg(got, want) + compare_cgram(got, want);
        equal += diff.empty();
        if (scene.map() == IntroScene::kFirstMap)
            check(diff.empty(), std::format("{} ohne WRAM-Abzug: BG-Seite{}", name, diff.empty() ? " gleich" : diff));
    });
    evermore::test::progress("intro_checkpoints_bg_without_wram", equal, std::size(kCheckpoints));
}

// Was am Zufall der Leerlaufschleife hängt: mit dem Zufall des Originals im Blitzdurchlauf (IntroScene::set_bolt_rng)
// sind an jedem Prüfpunkt des Vorspanns Sprite-Zeichen und OAM gleich, und die Tilemaps BG1/BG2 außer an 68 ($04C9,
// $0CC9, Ursache offen). Ohne ihn weichen ab 55 die Belegung der Sprite-Plätze und die Tilemaps auf Karte 70 ab.
EVERMORE_TEST_DATA(intro_obj_matches_oracle) {
    constexpr int kTilemapOpen = 68;
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    std::vector<std::uint8_t> wram;
    PpuState before;
    if (!read_start(oracle, wram, before)) return skip("kein WRAM/VRAM von Prüfpunkt 20 unter " + oracle.string());
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    std::vector<TracePass> trace;
    evermore::test::PassClock clock;
    if (!load_trace(rom_dir, trace, clock)) return;
    const auto dir =
        evermore::test::dump_dir(rom_dir, "EVERMORE_INTRO_BOLTS", std::filesystem::path("intro") / "bolts");
    const BoltRng rng = load_bolt_rng(dir / "rng.txt");
    if (rng.empty()) return skip("kein Zufall der Blitzdurchläufe unter " + dir.string());
    const std::map<int, Room> rooms = read_intro_rooms(rom);
    IntroScene scene(rom, lookup(rooms), wram, before);
    scene.set_bolt_rng([&rng](script::Vm& vm) {
        const auto it = rng.find(vm.r32(script::kTick));
        if (it == rng.end()) return;
        for (std::uint32_t i = 0; i < it->second.size(); ++i) vm.w16(script::kRng + 2 * i, it->second[i]);
    });
    TickRunner runner(scene);
    int equal = 0, checked = 0;
    each_checkpoint(oracle, clock, runner, [&](const char* name, const PpuState& got, const PpuState& want) {
        ++checked;
        const std::string diff = compare_obj(got, want);
        const bool maps = std::equal(got.vram.begin(), got.vram.begin() + 0x1000, want.vram.begin());
        equal += diff.empty();
        check(diff.empty(), std::format("{}: OBJ-Seite{}", name, diff.empty() ? " gleich" : diff));
        const bool open = std::atoi(name) == kTilemapOpen;
        check(maps != open, std::format("{}: Tilemaps BG1/BG2 {}{}", name, maps ? "gleich" : "anders",
                                        open ? " (offen; gleich: kTilemapOpen entfernen)" : ""));
    });
    if (checked == 0) return skip("keine Vorspann-Prüfpunkte unter " + oracle.string());
    evermore::test::progress("intro_checkpoints_obj", equal, std::size(kCheckpoints));
}

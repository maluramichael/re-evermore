// Vorspann (engine/scene/intro): Takt für Takt gegen den Mesen-Mitschnitt secret-of-evermore-re
// tools/mesen/intro_trace.lua (gleiche Eingaben wie das Slice-Orakel, ab dem Spielstand von Prüfpunkt 20). Je Durchlauf
// der Hauptschleife: Bild, Zähler, Läufersperre, Karte, Helligkeit, Blende, Kamera, Lied, Flags, Variablen $2834, die
// Fensterstruktur $034D, die Slotliste (Zeiger, Zustand, Weckzeit, Rufer, Figur) und die Figurenkette (Adresse, Lage).
// Mitschnitt: <rom-ordner>/../intro/trace1 oder EVERMORE_INTRO_TRACE; Startzustand: WRAM von Prüfpunkt 20 im Orakel.
#include <format>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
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

std::string hex_bytes(const script::Vm& vm, std::uint32_t first, std::uint32_t last) {
    std::string out;
    for (std::uint32_t a = first; a <= last; ++a) out += std::format("{:02X}", vm.mem[a]);
    return out;
}

// Dieselbe Sicht wie intro_trace.lua, aus dem Zustand der Szene.
std::map<std::string, std::string> engine_view(const IntroScene& s) {
    const script::Vm& vm = s.script();
    const auto w = [&](std::uint16_t a) { return std::format("{:04X}", vm.r16(a)); };
    std::map<std::string, std::string> m = {
        {"g", w(0x1438)},  {"m", w(0x0ADB)},  {"b", std::format("{:02X}", vm.mem[0x0106])},
        {"fd", w(0x0B83)}, {"tx", w(0x242B)}, {"ty", w(0x242D)},
        {"sp", w(0x242F)}, {"bf", w(0xBF)},   {"c1", w(0xC1)},
        {"cx", w(0x59)},   {"cy", w(0x5B)},   {"fr", w(0x0F3A)},
        {"so", w(0x0E4D)}, {"fl", hex_bytes(vm, 0x22E9, 0x2300)}, {"vb", hex_bytes(vm, 0x2834, 0x2873)},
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
    for (const auto& f : s.figures()) ent += std::format("{}{:04X}:{:04X}/{:04X}", ent.empty() ? "" : ",", f.addr, f.x, f.y);
    m["ent"] = ent;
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
constexpr const char* kKeys[] = {"g", "m",  "b",  "fd", "tx", "ty", "sp", "bf", "c1",  "cx",
                                 "cy", "fr", "so", "fl", "vb", "tw", "list", "ent"};

struct Tally {
    int passes = 0, equal = 0, frames_equal = 0;
    std::map<std::string, int> bad;
    std::string first;
    bool detail = false;  // beim ersten abweichenden Durchlauf alle Felder melden
    std::string first_frame;
};

void compare_pass(const IntroScene& scene, const TracePass& t, Tally& tally) {
    ++tally.passes;
    tally.frames_equal += scene.frame() == t.frame;
    if (scene.frame() != t.frame && tally.first_frame.empty())
        tally.first_frame = std::format(", erstes anderes Bild: Takt {:X} Bild {} statt {}", t.tick, scene.frame(), t.frame);
    const auto e = engine_view(scene);
    bool same = true;
    for (const char* k : kKeys) {
        const auto it = t.v.find(k);
        if (it == t.v.end()) continue;
        const std::string want = std::string(k) == "ent" ? trace_figures(it->second) : it->second;
        if (e.at(k) == want) continue;
        if (same && tally.first.empty())
            tally.first = std::format("Takt {:X} (Bild {}, Szene {}):", t.tick, t.frame, scene.frame());
        if (same && tally.first.back() == ':') tally.detail = true;
        same = false;
        ++tally.bad[k];
        if (tally.detail) tally.first += std::format("\n       {} = {}\n       {}   {} (Original)", k, e.at(k), k, want);
    }
    tally.detail = false;
    tally.equal += same;
}

}  // namespace

EVERMORE_TEST_DATA(intro_matches_mesen_trace) {
    const auto dir = evermore::test::dump_dir(rom_dir, "EVERMORE_INTRO_TRACE", std::filesystem::path("intro") / "trace1");
    if (!evermore::test::require_dump(dir / "passes.txt", "Vorspann-Mitschnitt")) return;
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    std::vector<std::uint8_t> wram;
    if (!evermore::test::read_file(oracle / "20-name-junge-eingegeben" / "wram.bin", wram) || wram.size() != 0x20000)
        return skip("kein WRAM von Prüfpunkt 20 unter " + oracle.string());
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const std::vector<TracePass> trace = load_passes(dir / "passes.txt");
    std::map<std::uint32_t, std::size_t> by_tick;
    for (std::size_t i = 0; i < trace.size(); ++i) by_tick.emplace(trace[i].tick, i);

    IntroScene scene(rom, wram);
    Tally tally;
    std::uint32_t last_tick = 0;
    scene.on_pass = [&](const IntroScene& s) {
        last_tick = s.script().r32(script::kTick);
        const auto it = by_tick.find(last_tick);
        if (it != by_tick.end()) compare_pass(s, trace[it->second], tally);
    };
    const int last_frame = trace.back().frame;
    while (scene.frame() < last_frame && scene.script().error.empty() && tally.first.empty()) scene.step();
    check(scene.script().error.empty(), "VM ohne Fehler: " + scene.script().error);
    std::string bad;
    for (const auto& [k, n] : tally.bad) bad += std::format(" {}:{}", k, n);
    check(tally.first.empty(), std::format("{} von {} Durchläufen gleich, Bild gleich in {}, bis Bild {}{}{}",
                                           tally.equal, tally.passes, tally.frames_equal, scene.frame(),
                                           tally.first_frame + (tally.first.empty() ? "" : ": " + tally.first), bad));
    evermore::test::progress("intro_passes", tally.equal, static_cast<long long>(trace.size()));
}

// Intro (engine/scene/intro): tick for tick against the Mesen recording secret-of-evermore-re
// tools/mesen/intro_trace.lua (same inputs as the slice oracle, from the save of checkpoint 20). Per pass of the main
// loop: frame, counters, walker lock, map, brightness, fade, camera, song, shake, flags, variables $2834, the window
// structure $034D, the slot list (pointer, state, wake time, caller, figure) and the figure chain (address,
// position). Recording: <rom folder>/../intro/trace2 or EVERMORE_INTRO_TRACE; start state: WRAM of checkpoint 20
// in the oracle.
// The engine does not rebuild lost ticks (docs/plan.md): checkpoints and sound commands of the original go by frame
// and tick per pass (PassClock) to the tick they lie in and are compared there.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include "core/format.h"
#include "core/span.h"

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
    std::map<std::string, std::string> v;  // key -> text as in the recording
};

std::vector<TracePass> load_passes(const std::filesystem::path& path) {
    std::vector<TracePass> out;
    std::ifstream in(path);
    for (std::string line; evermore::test::read_line(in, line);) {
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
    for (std::uint32_t a = first; a <= last; ++a) out += evermore::format("{:02X}", vm.mem[a]);
    return out;
}

// The same view as intro_trace.lua, from the state of the scene.
std::map<std::string, std::string> engine_view(const IntroScene& s) {
    const script::Vm& vm = s.script();
    const auto w = [&](std::uint16_t a) { return evermore::format("{:04X}", vm.r16(a)); };
    std::map<std::string, std::string> m = {{"g", w(0x1438)},
                                            {"m", w(0x0ADB)},
                                            {"b", evermore::format("{:02X}", vm.mem[0x0106])},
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
        list += evermore::format("{}{:04X}:{:02X}{:04X}/{:X}/{:04X}{:04X}/{:X}/{:X}", list.empty() ? "" : ",", sl,
                                 vm.mem[sl + 2u], vm.r16(sl), vm.r16(sl + 3u), vm.r16(sl + 7u), vm.r16(sl + 5u),
                                 vm.r16(sl + 11u), vm.r16(sl + 13u));
    }
    m["list"] = list;
    std::string ent;
    for (const std::uint16_t f : s.figures())
        ent +=
            evermore::format("{}{:04X}:{:04X}/{:04X}", ent.empty() ? "" : ",", f, vm.r16(f + 0x1Au), vm.r16(f + 0x1Cu));
    m["ent"] = ent;
    // Whole figure fields as in the recording: x/y/+$3C/+$06 (24 bit)/+$09 (24 bit)/+$10/+$12/+$22.
    std::string fig;
    const auto r24 = [&vm](std::uint16_t a) { return vm.r16(a) | vm.mem[a + 2u] << 16; };
    for (const std::uint16_t f : s.figures())
        fig +=
            evermore::format("{}{:04X}:{:04X}/{:04X}/{:04X}/{:06X}/{:06X}/{:04X}/{:04X}/{:04X}", fig.empty() ? "" : ",",
                             f, vm.r16(f + 0x1Au), vm.r16(f + 0x1Cu), vm.r16(f + 0x3Cu), r24(script::u16(f + 6)),
                             r24(script::u16(f + 9)), vm.r16(f + 0x10u), vm.r16(f + 0x12u), vm.r16(f + 0x22u));
    m["fig"] = fig;
    return m;
}

// Figure chain of the recording with address and position only (the figure engine keeps the other fields).
std::string trace_figures(const std::string& ent) {
    std::string out;
    std::istringstream s(ent);
    for (std::string e; std::getline(s, e, ',');) out += (out.empty() ? "" : ",") + e.substr(0, 14);
    return out;
}

// Fields that are compared, with names for the message.
constexpr const char* kKeys[] = {"g",  "m",  "b",  "fd", "tx", "ty", "sp", "bf",   "c1", "cx",
                                 "cy", "fr", "so", "sh", "fl", "vb", "tw", "list", "ent"};

struct Tally {
    int passes = 0, equal = 0, figures_equal = 0;
    int shake_tolerated = 0;  // passes with shake whose window differs only in the random offset
    int first_map_passes = 0, first_map_figures_equal = 0;  // map 49: there the figure fields are required
    std::string first_figures;                              // first pass with other figure fields
    std::map<std::string, int> bad;
    std::string first;
    bool detail = false;  // at the first differing pass report all fields
};

// Named exception: while shaking ($C3 != 0) the game takes the offset $C5/$C7 from the random numbers ($9098AA). The
// original also uses up random numbers in its idle loop ($8F97C8 after $808FED: path search of the control blocks
// until the frame counter $0100 moves on), so depending on CPU time; the engine does not rebuild that (docs/plan.md,
// lost ticks). Only when both shake in this pass (key sh, compared strictly) does the window cx/cy count as equal,
// if the camera bf/c1 is equal (compared strictly) and both offsets in the window lie in the swing $2409/$240B. A
// recording without sh does not know the shaking of the original: then no exception.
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
            tally.first = evermore::format("Takt {:X} (Bild {}, Szene {}):", t.tick, t.frame, scene.frame());
        if (same && tally.first.back() == ':') tally.detail = true;
        same = false;
        ++tally.bad[k];
        if (tally.detail)
            tally.first += evermore::format("\n       {} = {}\n       {}   {} (Original)", k, e.at(k), k, want);
    }
    tally.detail = false;
    tally.equal += same;
    tally.shake_tolerated += same && shaken;
    if (const auto it = t.v.find("ent"); it != t.v.end()) {
        const bool figs = e.at("fig") == it->second;
        tally.figures_equal += figs;
        if (const auto m = t.v.find("m");
            m != t.v.end() && m->second == evermore::format("{:04X}", IntroScene::kFirstMap)) {
            ++tally.first_map_passes;
            tally.first_map_figures_equal += figs;
        }
        if (!figs && tally.first_figures.empty())
            tally.first_figures = evermore::format("Takt {:X} (Bild {}):\n       {}\n       {} (Original)", t.tick,
                                                   t.frame, e.at("fig"), it->second);
    }
}

// Recording of the intro (passes.txt) and its clock; false without a recording.
bool load_trace(const std::string& rom_dir, std::vector<TracePass>& trace, evermore::test::PassClock& clock) {
    const auto dir = evermore::test::intro_trace_dir(rom_dir);
    if (!evermore::test::require_dump(dir / "passes.txt", "Vorspann-Mitschnitt")) return false;
    trace = load_passes(dir / "passes.txt");
    clock = evermore::test::PassClock::from_passes(dir / "passes.txt");
    return !trace.empty();
}

// Leads the scene tick for tick to where the original shows a frame: on_pass belongs to the walker (extra is passed
// on), clock is the clock of the engine's run.
class TickRunner {
public:
    explicit TickRunner(IntroScene& scene, const std::function<void(const IntroScene&)>& extra = {}) : scene_(scene) {
        scene_.on_pass = [this, extra](const IntroScene& s) {
            const std::uint32_t t = s.script().r32(script::kTick);
            clock.add(s.frame(), t);
            begun_[t] = s.frame();
            last_ = t;
            if (want_ && t == *want_ + 1 && !shot_) shot_ = s.ppu();  // frame after the wanted tick
            if (extra) extra(s);
        };
    }
    // Frame of the scene at.frames_after frames after the start of tick at.tick, at most up to the next pass (after
    // that the original has only lost ticks). Without lost ticks the engine needs at most as many frames as the
    // original up to frame. Empty if out is set, else the reason.
    std::string view(const evermore::test::PassClock::At& at, int frame, PpuState& out) {
        want_ = at.tick;
        shot_.reset();
        const auto ready = [&] {
            const auto it = begun_.find(at.tick);
            return shot_ || (it != begun_.end() && scene_.frame() >= it->second + at.frames_after);
        };
        while (!ready() && scene_.script().error.empty() && scene_.frame() <= frame) scene_.step();
        if (!scene_.script().error.empty()) return "VM error: " + scene_.script().error;
        if (!ready())
            return evermore::format("tick {:X} not reached up to frame {} (engine frame {})", at.tick, frame,
                                    scene_.frame());
        out = shot_ ? *shot_ : scene_.ppu();
        return "";
    }
    std::uint32_t last_tick() const { return last_; }
    evermore::test::PassClock clock;

private:
    IntroScene& scene_;
    std::map<std::uint32_t, int> begun_;  // tick -> frame of the engine in which it began
    std::uint32_t last_ = 0;
    std::optional<std::uint32_t> want_;
    std::optional<PpuState> shot_;
};

}  // namespace

namespace {
// Checkpoints of the oracle in the intro (docs/slice.md), by name.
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

// The whole CGRAM, the OBJ colours too (their rows are loaded partly by the map loader, $90D043). Required at every
// checkpoint.
std::string compare_cgram(const PpuState& got, const PpuState& want) {
    std::size_t bad = 0, first = got.cgram.size();
    for (std::size_t i = 0; i < got.cgram.size(); ++i) {
        if (got.cgram[i] == want.cgram[i]) continue;
        if (!bad++) first = i;
    }
    if (!bad) return "";
    return evermore::format(" CGRAM {} colours differ (from {}: {:04X} instead of {:04X})", bad, first,
                            got.cgram[first], want.cgram[first]);
}

// BG side at the checkpoint: tilemaps BG1-BG3, BG characters, brightness, screens, scroll values BG1/BG2.
std::string compare_bg(const PpuState& got, const PpuState& want) {
    std::string out;
    const auto bytes = [&](const char* what, std::size_t from, std::size_t to) {
        int bad = 0;
        for (std::size_t a = from; a < to; ++a) bad += got.vram[a] != want.vram[a];
        std::size_t first = to;
        for (std::size_t a = from; a < to && first == to; ++a)
            if (got.vram[a] != want.vram[a]) first = a;
        if (bad) out += evermore::format(" {} {} bytes differ (from ${:04X})", what, bad, first);
    };
    bytes("Tilemaps BG1/BG2", 0, 0x1000);
    bytes("Tilemap BG3", 0x1000, 0x1800);
    bytes("Fensterkacheln", 0x1800, 0x4000);
    bytes("BG-Zeichen", 0x4000, 0xC000);
    const PpuRegs& g = got.regs;
    const PpuRegs& w = want.regs;
    if (g.inidisp != w.inidisp) out += evermore::format(" INIDISP {:02X} instead of {:02X}", g.inidisp, w.inidisp);
    if (g.tm != w.tm) out += evermore::format(" TM {:02X} instead of {:02X}", g.tm, w.tm);
    for (std::size_t i = 0; i < 3; ++i)
        if (g.hofs[i] != w.hofs[i] || g.vofs[i] != w.vofs[i])
            out += evermore::format(" BG{} {}/{} instead of {}/{}", i + 1, g.hofs[i], g.vofs[i], w.hofs[i], w.vofs[i]);
    return out;
}
}  // namespace

namespace {
// OBJ side at the checkpoint: sprite characters $C000-$FFFF and OAM (compare_bg checks the OBJ colours with CGRAM).
std::string compare_obj(const PpuState& got, const PpuState& want) {
    std::string out;
    const auto part = [&out](const char* what, const auto& g, const auto& w, std::size_t from) {
        std::size_t bad = 0, first = g.size();
        for (std::size_t i = from; i < g.size(); ++i) {
            if (g[i] == w[i]) continue;
            if (!bad++) first = i;
        }
        if (bad) out += evermore::format(" {} {} differ (from ${:04X})", what, bad, first);
    };
    part("Sprite-Zeichen", got.vram, want.vram, 0xC000);
    part("OAM", got.oam, want.oam, 0);
    return out;
}

// Random numbers on entry into the flash pass $90DE81 per tick (secret-of-evermore-re tools/mesen/intro_bolt_rng.lua,
// rng.txt: "<frame> <tick hex> <4 words hex>").
using BoltRng = std::map<std::uint32_t, std::array<std::uint16_t, 4>>;
BoltRng load_bolt_rng(const std::filesystem::path& path) {
    BoltRng out;
    std::ifstream in(path);
    for (std::string line; evermore::test::read_line(in, line);) {
        std::istringstream s(line);
        int frame = 0;
        std::uint32_t tick = 0;
        std::array<std::uint16_t, 4> w{};
        if (s >> frame >> std::hex >> tick >> w[0] >> w[1] >> w[2] >> w[3]) out[tick] = w;
    }
    return out;
}

// Start state: dump of checkpoint 20 (name entered), WRAM 128 KiB and VRAM 64 KiB.
bool read_start(const std::filesystem::path& oracle, std::vector<std::uint8_t>& wram, PpuState& before) {
    const auto dir = oracle / "20-name-junge-eingegeben";
    bool still = false;
    std::string err;
    return evermore::test::read_file(dir / "wram.bin", wram) && wram.size() == 0x20000 &&
           load_oracle_checkpoint(dir.wstring(), before, still, err);
}

struct SoundCmd {
    std::uint32_t tick;
    int cmd, p0, p1;
    bool operator==(const SoundCmd& o) const { return tick == o.tick && cmd == o.cmd && p0 == o.p0 && p1 == o.p1; }
};

std::vector<SoundCmd> logged_sounds(std::istream& in, const evermore::test::PassClock& trace, std::uint32_t last_tick) {
    std::vector<SoundCmd> want;
    int port[4] = {};
    for (std::string line; evermore::test::read_line(in, line);) {
        int frame = 0, p = 0, value = 0;
        if (std::sscanf(line.c_str(), "frame=%d port=%d value=%d", &frame, &p, &value) != 3 || p < 0 || p > 3) continue;
        port[p] = value;
        evermore::test::PassClock::At at;
        // After the frame of the last pass (tick last_tick) lies play the recording no longer counts.
        if (p != 3 || !trace.at(frame, at) || at.tick > last_tick || (at.tick == last_tick && at.frames_after > 0))
            continue;
        if (value == 0x0E) {
            for (int k = 0; k < 2 && !want.empty() && want.back().tick == at.tick; ++k) want.pop_back();
            continue;
        }
        if (value == 0x02 || value == 0x06) continue;
        want.push_back({at.tick, value, port[0], port[1]});
    }
    return want;
}

std::vector<SoundCmd> engine_sounds(const IntroScene& scene, const evermore::test::PassClock& run,
                                    std::uint32_t last_tick) {
    std::vector<SoundCmd> got;
    for (const SoundCommand& c : scene.apu_commands()) {
        evermore::test::PassClock::At at;
        if (run.at(c.frame, at) && (at.tick < last_tick || (at.tick == last_tick && at.frames_after == 0)))
            got.push_back({at.tick, c.cmd, c.p0, c.p1});
    }
    return got;
}

std::string sound_at(const std::vector<SoundCmd>& v, std::size_t i) {
    return i < v.size() ? evermore::format("Takt {:X} ${:02X} {:02X} {:02X}", v[i].tick, v[i].cmd, v[i].p0, v[i].p1)
                        : std::string("keins");
}

// Commands to the sound driver against the port log of the slice run (tools/mesen/apu_slice.lua, ports.txt:
// port 0-3 per command, port 3 last), in the timing of the original (frame via trace into the tick, frame of the
// engine via run), up to the last tick of the scene. Songs are started by the flow (song()): $0E and the loader's
// two commands before it ($8C85E7: $1C, $1A) as well as $02 and $06 after the upload do not count.
void compare_sounds(const std::string& rom_dir, const IntroScene& scene, const evermore::test::PassClock& trace,
                    const evermore::test::PassClock& run, std::uint32_t last_tick) {
    const auto file =
        evermore::test::dump_dir(rom_dir, "EVERMORE_APU_SLICE", std::filesystem::path("apu") / "slice") / "ports.txt";
    std::ifstream in(file);
    if (!in) return skip("kein Port-Protokoll unter " + file.string());
    const std::vector<SoundCmd> want = logged_sounds(in, trace, last_tick);
    const std::vector<SoundCmd> got = engine_sounds(scene, run, last_tick);
    std::size_t same = 0;
    while (same < want.size() && same < got.size() && want[same] == got[same]) ++same;
    std::string diff;
    if (same < std::max(want.size(), got.size()))
        diff = ", erstes anderes: " + sound_at(got, same) + " statt " + sound_at(want, same);
    check(same == want.size() && same == got.size(),
          evermore::format("sound commands up to tick {:X}: {} of {} equal{}", last_tick, same, want.size(), diff));
}

// Read the maps of the intro before the game tick, as GameData does.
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
// The original's random numbers in every flash pass (IntroScene::set_bolt_rng); empty without a recording.
BoltRng intro_bolt_rng(const std::string& rom_dir) {
    return load_bolt_rng(
        evermore::test::dump_dir(rom_dir, "EVERMORE_INTRO_BOLTS", std::filesystem::path("intro") / "bolts") /
        "rng.txt");
}

// rng has to live longer than the scene.
void feed_bolt_rng(IntroScene& scene, const BoltRng& rng) {
    scene.set_bolt_rng([&rng](script::Vm& vm) {
        const auto it = rng.find(vm.r32(script::kTick));
        if (it == rng.end()) return;
        for (std::uint32_t i = 0; i < it->second.size(); ++i) vm.w16(script::kRng + 2 * i, it->second[i]);
    });
}
}  // namespace

// Song change in the clock (tests/support.h): with the NMI off the original shows the picture of the MUSIC command,
// like checkpoint 58 (tick $3518: MUSIC in frame 15225, next command in frame 15309, next pass in frame 15311).
EVERMORE_TEST(intro_clock_song_load) {
    evermore::test::PassClock clock;
    clock.add(15225, 0x3518);
    clock.add(15311, 0x3519);
    check(!clock.knows_song_loads(), "without ops.txt the clock knows no song changes");
    clock.add_song_load(0x3518, 15225, 15309);
    evermore::test::PassClock::At held, after, next;
    check(clock.at(15265, held) && held.tick == 0x3518 && held.frames_after == 0 && clock.at(15310, after) &&
              after.tick == 0x3518 && after.frames_after == 1 && clock.at(15312, next) && next.tick == 0x3519 &&
              next.frames_after == 1,
          "load frames do not count: the picture stays at the MUSIC command, then the pass runs on");
}

namespace {
// All checkpoints of the intro in order: the picture of the scene in the checkpoint's tick and the dump.
using CheckpointVisitor = std::function<void(const char* name, const PpuState& got, const PpuState& want)>;
void each_checkpoint(const std::filesystem::path& oracle, const evermore::test::PassClock& clock, TickRunner& runner,
                     const CheckpointVisitor& visit) {
    for (const char* name : kCheckpoints) {
        const auto dir = oracle / name;
        const int f = oracle_frame(dir);
        PpuState want, got;
        bool still = false;
        std::string err;
        evermore::test::PassClock::At at;
        if (f < 0 || !load_oracle_checkpoint(dir.wstring(), want, still, err)) continue;  // checkpoint missing: skipped
        if (std::atoi(name) == evermore::test::kSongLoadCheckpoint && !clock.knows_song_loads()) {
            skip(std::string(name) + ": liegt in einem Liedwechsel, ops.txt neben passes.txt fehlt");
            continue;
        }
        if (!clock.at(f, at)) {
            check(false, evermore::format("{} (frame {}): before the first pass of the recording", name, f));
            continue;
        }
        if (const std::string why = runner.view(at, f, got); !why.empty()) {
            check(false, evermore::format("{} (frame {}): {}", name, f, why));
            break;
        }
        visit(name, got, want);
    }
}
}  // namespace

namespace {
// Without the original's random numbers row 3 of the tilemaps BG1/BG2 at 59 to 68 depends on our own shake (which
// columns the streaming writes): these bytes then do not count.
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
    if (rom.empty()) return check(false, "Europe ROM loaded");
    std::vector<TracePass> trace;
    evermore::test::PassClock clock;
    if (!load_trace(rom_dir, trace, clock)) return;
    // Row 3 of the tilemaps on map 70 depends through the shake from frame 15425 on on the idle loop's random numbers.
    const BoltRng rng = intro_bolt_rng(rom_dir);
    const std::map<int, Room> rooms = read_intro_rooms(rom);
    IntroScene scene(rom, lookup(rooms), wram, before);
    if (!rng.empty()) feed_bolt_rng(scene, rng);
    TickRunner runner(scene);
    int equal = 0, checked = 0;
    each_checkpoint(oracle, clock, runner, [&](const char* name, const PpuState& got, const PpuState& want) {
        const std::string colors = compare_cgram(got, want);
        check(colors.empty(), evermore::format("{}: {}", name, colors.empty() ? "CGRAM equal" : colors));
        PpuState seen = got;
        if (rng.empty()) ignore_shake_row(std::atoi(name), want, seen);
        const std::string diff = compare_bg(seen, want);
        ++checked;
        equal += diff.empty() && colors.empty();
        check(diff.empty(), evermore::format("{}: BG side{}", name, diff.empty() ? " equal" : diff));
    });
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
    if (rom.empty()) return check(false, "Europe ROM loaded");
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
    // Without lost ticks the engine needs for every tick at most as many frames as the original.
    while (runner.last_tick() < last_trace_tick && scene.frame() < trace.back().frame && scene.script().error.empty() &&
           tally.first.empty())
        scene.step();
    // A command not rebuilt ends the comparison: up to there everything has to be equal, the rest counts as open
    // through progress(). Every other VM error is an error.
    const std::string& err = scene.script().error;
    const bool open_op = err.find("ohne Nachbau") != std::string::npos;
    check(err.empty() || open_op, "VM without errors: " + err);
    if (open_op) std::printf("     Nachbau endet hier: %s\n", err.c_str());
    std::string bad;
    for (const auto& [k, n] : tally.bad) bad += evermore::format(" {}:{}", k, n);
    check(tally.first.empty(), evermore::format("{} of {} passes equal, up to tick {:X} (frame {} of the engine){}{}",
                                                tally.equal, tally.passes, runner.last_tick(), scene.frame(),
                                                tally.first.empty() ? "" : ": " + tally.first, bad));
    evermore::test::progress("intro_passes", tally.equal, static_cast<long long>(trace.size()));
    evermore::test::progress("intro_passes_figures", tally.figures_equal, static_cast<long long>(trace.size()));
    check(tally.first_map_passes > 0 && tally.first_map_figures_equal == tally.first_map_passes,
          evermore::format("figure fields on map {}: {} of {} passes equal", IntroScene::kFirstMap,
                           tally.first_map_figures_equal, tally.first_map_passes));
    if (!tally.first_figures.empty())
        std::printf("     Figurenfelder zuerst anders: %s\n", tally.first_figures.c_str());
    if (tally.shake_tolerated > 0)
        std::printf("     davon %d Durchläufe mit Beben, Ausschnitt nur im Zufallsversatz anders (Leerlauf $8F97C8)\n",
                    tally.shake_tolerated);
    compare_sounds(rom_dir, scene, trace_clock, runner.clock, runner.last_tick());
}

// New game, loader of map 49 and the first passes: WRAM areas with figures, party, palettes and random numbers
// against dumps of the original at the start of a pass (secret-of-evermore-re tools/mesen/intro_wram_dump.lua, files
// pass_<frame>_<tick>.bin below <rom folder>/../intro/wram1 or EVERMORE_INTRO_WRAM).
namespace {
struct WramRange {
    const char* what;
    std::size_t from, to;  // half-open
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
// strict: every difference is an error; otherwise only reported. Returns: equal areas.
int compare_wram(const std::string& at, evermore::span<const std::uint8_t> got, evermore::span<const std::uint8_t> want,
                 bool strict) {
    int same = 0;
    for (const WramRange& r : kWramRanges) {
        std::string diff;
        int bad = 0;
        for (std::size_t a = r.from; a < r.to; ++a) {
            if (got[a] == want[a]) continue;
            if (++bad <= 8) diff += evermore::format(" ${:04X}={:02X}/{:02X}", a, got[a], want[a]);
        }
        const std::string line = evermore::format("{} {}: {} bytes differ (engine/original){}", at, r.what, bad, diff);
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
    if (rom.empty()) return check(false, "Europe ROM loaded");
    const std::map<int, Room> rooms = read_intro_rooms(rom);
    IntroScene scene(rom, lookup(rooms), wram, before);
    std::map<std::uint32_t, std::vector<std::uint8_t>> got;
    scene.on_pass = [&](const IntroScene& s) {
        const std::uint32_t t = s.script().r32(script::kTick);
        if (want.count(t) != 0) got[t].assign(s.script().mem.begin(), s.script().mem.end());
    };
    for (int i = 0; i < 400 && got.size() < want.size() && scene.script().error.empty(); ++i) scene.step();
    // Required is the first pass. After that open: random numbers and delay counter (while loading the song the
    // original loses 85 frames, the engine does not, docs/plan.md), the dog's trail ($8FA784 from $8FC279) and fields
    // +$18/+$84 of the other figures; intro_matches_mesen_trace checks the figure fields of the recording.
    int same = 0;
    for (const auto& [tick, w] : want) {
        const auto it = got.find(tick);
        if (it == got.end()) {
            check(false, evermore::format("tick {:X} reached: {}", tick, scene.script().error));
            continue;
        }
        same += compare_wram(evermore::format("Takt {:X}", tick), it->second, w, tick == want.begin()->first);
    }
    evermore::test::progress("intro_start_passes_wram_ranges", same,
                             static_cast<long long>(want.size() * std::size(kWramRanges)));
}

// As in the flow: the intro begins without the WRAM dump (IntroScene::start_memory), only with the picture of the
// name entry. Up to the first map change (checkpoints 21-26, text panels and subtitles on BG3) this must not change
// anything; after that the loader inherits bank $7F, the streaming buffers and row 7 of the palette buffer from WRAM
// (open, counts through progress).
EVERMORE_TEST_DATA(intro_bg_without_wram) {
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    std::vector<std::uint8_t> wram;
    PpuState before;
    if (!read_start(oracle, wram, before)) return skip("kein WRAM/VRAM von Prüfpunkt 20 unter " + oracle.string());
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europe ROM loaded");
    const std::map<int, Room> rooms = read_intro_rooms(rom);
    std::vector<TracePass> trace;
    evermore::test::PassClock clock;
    if (!load_trace(rom_dir, trace, clock)) return;
    // The pass counter $0B19 comes from title and name entry; as in the original, so that the ticks fit the clock.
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
            check(diff.empty(),
                  evermore::format("{} without WRAM dump: BG side{}", name, diff.empty() ? " equal" : diff));
    });
    evermore::test::progress("intro_checkpoints_bg_without_wram", equal, std::size(kCheckpoints));
}

// What depends on the idle loop's random numbers: with the original's random numbers in the flash pass
// (IntroScene::set_bolt_rng) sprite characters, OAM and the tilemaps BG1/BG2 are equal at every checkpoint of the
// intro. Without it the use of the sprite slots and the tilemaps on map 70 differ from 55 on.
EVERMORE_TEST_DATA(intro_obj_matches_oracle) {
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    std::vector<std::uint8_t> wram;
    PpuState before;
    if (!read_start(oracle, wram, before)) return skip("kein WRAM/VRAM von Prüfpunkt 20 unter " + oracle.string());
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europe ROM loaded");
    std::vector<TracePass> trace;
    evermore::test::PassClock clock;
    if (!load_trace(rom_dir, trace, clock)) return;
    const BoltRng rng = intro_bolt_rng(rom_dir);
    if (rng.empty()) return skip("kein Zufall der Blitzdurchläufe (intro/bolts/rng.txt)");
    const std::map<int, Room> rooms = read_intro_rooms(rom);
    IntroScene scene(rom, lookup(rooms), wram, before);
    feed_bolt_rng(scene, rng);
    TickRunner runner(scene);
    int equal = 0, checked = 0;
    each_checkpoint(oracle, clock, runner, [&](const char* name, const PpuState& got, const PpuState& want) {
        ++checked;
        const std::string diff = compare_obj(got, want);
        const bool maps = std::equal(got.vram.begin(), got.vram.begin() + 0x1000, want.vram.begin());
        equal += diff.empty();
        check(diff.empty(), evermore::format("{}: OBJ side{}", name, diff.empty() ? " equal" : diff));
        check(maps, evermore::format("{}: Tilemaps BG1/BG2 {}", name, maps ? "equal" : "differ"));
    });
    if (checked == 0) return skip("keine Vorspann-Prüfpunkte unter " + oracle.string());
    evermore::test::progress("intro_checkpoints_obj", equal, std::size(kCheckpoints));
}

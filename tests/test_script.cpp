// Skript-VM (engine/script): Ausdrücke und Ablauf an einer Mini-ROM, dazu das Startskript der Titelszene (Karte 97)
// Takt für Takt gegen den Mesen-Mitschnitt (secret-of-evermore-re/tools/mesen/title_script_trace.lua).
#include <algorithm>
#include <array>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "rom/rom_check.h"
#include "scene/actors.h"
#include "scene/boot.h"
#include "script/main_loop.h"
#include "script/memory.h"
#include "script/ops.h"
#include "script/text_box.h"
#include "script/vm.h"
#include "support.h"
#include "text/font.h"
#include "text/window.h"

using namespace evermore;
using namespace evermore::script;
using evermore::test::check;
using evermore::test::skip;

namespace {
// Mini-ROM: Skript ab $93:8000 (gepackter Zeiger 0), Rest null.
struct MiniRom {
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(0x140000, 0);
    void put(std::uint32_t snes, std::initializer_list<std::uint8_t> code) {
        std::uint32_t at = snes & 0x3FFFFF;
        for (const std::uint8_t b : code) bytes[at++] = b;
    }
};

// Wert eines Ausdrucks über WRITE_W_2258 nach $2258 + 0
std::uint16_t eval(std::initializer_list<std::uint8_t> e) {
    MiniRom r;
    std::vector<std::uint8_t> code = {0x18, 0x00, 0x00};
    code.insert(code.end(), e.begin(), e.end());
    code.push_back(0x00);
    std::uint32_t at = 0x938000 & 0x3FFFFF;
    for (const std::uint8_t b : code) r.bytes[at++] = b;
    Vm vm(r.bytes);
    vm.spawn(0);
    vm.tick();
    check(vm.error.empty(), "Ausdruck ohne Fehler: " + vm.error);
    return vm.r16(kVarsA);
}
}  // namespace

EVERMORE_TEST(script_expressions) {
    check(eval({0x32, 0x29, 0x33, 0x9A}) == 5, "2 + 3");  // $29 legt ab, $1A addiert
    check(eval({0x32, 0x29, 0x33, 0x29, 0x34, 0x1A, 0x97}) == 14, "2 * (3 + 4)");
    check(eval({0x35, 0x29, 0x37, 0x9B}) == 0xFFFE, "5 - 7");
    check(eval({0x41, 0x29, 0x31, 0x9E}) == 1, "-15 < 1 (hi = $FFFF)");
    check(eval({0x04, 0xF1, 0xFF, 0x29, 0x31, 0x9E}) == 0, "$FFF1 < 1 ist falsch, wenn hi = 0");
    check(eval({0x34, 0x29, 0x30, 0x9C}) == 0, "Schieben um 0 ergibt 0 wie $8CEF06");
    check(eval({0x03, 0x00, 0x01, 0x29, 0x32, 0x98}) == 0x80, "256 / 2");
    check(eval({0x30, 0x94}) == 1, "logisches Nicht");
}

EVERMORE_TEST(script_flow) {
    MiniRom r;
    // Rufer ab $93:8100: SET_TWO; CALL_16_REL auf $93:8080 (der Abstand ist im Original immer negativ gemeint);
    // WRITE_W_2258 4 = 7; SLEEP 3; WRITE_W_2258 6 = 9; END
    r.put(0x938100, {0x1B, 0x00, 0x00, 0x02, 0x00, 0x02, 0x03,  // $2258 = 16, $225A = 24
                     0xA6, 0x79, 0xFF,                          // Kind: Befehl +7, Abstand -$87
                     0x18, 0x04, 0x00, 0xB7,                    // $225C = 7
                     0xA7, 0x03,                                // SLEEP 3
                     0x18, 0x06, 0x00, 0xB9, 0x00});            // $225E = 9, END
    r.put(0x938080, {0x18, 0x08, 0x00, 0xB1, 0x00});            // Kind: $2260 = 1, END
    Vm vm(r.bytes);
    vm.spawn(0x100);
    vm.tick();
    check(vm.error.empty(), "kein Fehler: " + vm.error);
    check(vm.r16(kVarsA) == 16 && vm.r16(kVarsA + 2) == 24, "SET_TWO: Kachel mal 8");
    check(vm.r16(kVarsA + 8) == 1 && vm.r16(kVarsA + 4) == 7, "Kind läuft im selben Durchlauf, dann der Rufer");
    vm.tick();
    check(vm.r16(kVarsA + 6) == 0, "SLEEP 3: im nächsten Durchlauf noch nicht");
    vm.tick();
    check(vm.r16(kVarsA + 6) == 9, "SLEEP 3: weiter, sobald $0B19 >= Start + 2");
    check(vm.r16(kList) == 0, "END ohne Rufer leert die Liste");
}

// Spiel (#3978): ein Befehl ohne Nachbau beendet den Slot samt Rufer, die anderen laufen weiter.
EVERMORE_TEST(script_gap_abandons_slot) {
    MiniRom r;
    r.put(0x938100, {0xA6, 0x80, 0xFF, 0x18, 0x04, 0x00, 0xB7, 0x00});  // CALL_16_REL $93:8080, danach $225C = 7
    r.put(0x938080, {0x9F, 0x00});                                      // Kind: $9F ist in der VM allein unbekannt
    r.put(0x938200, {0xA7, 0x01, 0x18, 0x06, 0x00, 0xB9, 0x00});        // SLEEP 1, $225E = 9
    Vm vm(r.bytes);
    std::string gap;
    vm.set_abandoned([&gap](Vm&, std::uint16_t, const std::string& what) { gap = what; });
    vm.spawn(0x100);
    vm.spawn(0x200);
    vm.tick();
    vm.tick();
    check(gap.find("$9F") != std::string::npos && vm.error.empty(), "Lücke gemeldet, VM läuft: " + gap);
    check(vm.r16(kVarsA + 4) == 0, "auch der Rufer ist weg");
    check(vm.r16(kVarsA + 6) == 9 && vm.r16(kList) == 0, "der zweite Slot läuft zu Ende");
}

// Wirt auf Karte 81 (#3978): Preis 10 in Talons, IF_MONEY_LT springt, TAKE_MONEY zieht ab.
EVERMORE_TEST(script_money) {
    for (const std::uint32_t have : {9u, 10u, 0x10000u}) {
        MiniRom r;
        // IF_MONEY_LT 10 -> ans Ende; TAKE_MONEY 10; $2258 = 1; END
        r.put(0x938100,
              {0x0B, 0xB0, 0x0A, 0x00, 0x00, 0x0A, 0x00, 0x7D, 0xB0, 0x0A, 0x00, 0x00, 0x18, 0x00, 0x00, 0xB1, 0x00});
        Vm vm(r.bytes);
        vm.w16(kMoney, static_cast<std::uint16_t>(have));
        vm.mem[kMoney + 2] = static_cast<std::uint8_t>(have >> 16);
        vm.spawn(0x100);
        vm.tick();
        const std::uint32_t left = vm.r16(kMoney) | static_cast<std::uint32_t>(vm.mem[kMoney + 2]) << 16;
        const bool pays = have >= 10;
        check(vm.error.empty() && left == (pays ? have - 10 : have) && vm.r16(kVarsA) == (pays ? 1 : 0),
              "Kasse " + std::to_string(have) + " -> " + std::to_string(left) + " " + vm.error);
    }
}

namespace {
// Eine Zeile des Mitschnitts: Stand am Anfang eines Takts (nach $0B19++, vor dem Läufer)
struct TraceTick {
    int frame = 0;
    std::map<std::string, std::uint32_t> v;
    std::string flags;  // $22E9-$22F3 als Hex
    std::string rng;    // $0133-$013A als Hex
};

std::vector<TraceTick> load_trace(const std::string& path) {
    std::vector<TraceTick> out;
    std::ifstream in(path);
    for (std::string line; evermore::test::read_line(in, line);) {
        std::istringstream s(line);
        TraceTick t;
        std::string tick, kv;
        s >> t.frame >> tick;
        while (s >> kv) {
            const auto eq = kv.find('=');
            if (eq == std::string::npos) continue;
            const std::string key = kv.substr(0, eq);
            if (key == "fl")
                t.flags = kv.substr(eq + 1);
            else if (key == "rng")
                t.rng = kv.substr(eq + 1);
            else if (key == "list")
                continue;  // ganze Slotliste, nur zum Lesen des Mitschnitts
            else
                t.v[key] = static_cast<uint32_t>(std::stoul(kv.substr(eq + 1), nullptr, 16));
        }
        out.push_back(t);
    }
    return out;
}

std::map<std::string, std::uint32_t> engine_view(const Vm& vm) {
    std::map<std::string, std::uint32_t> m = {{"tx", vm.r16(kCamTargetX)}, {"ty", vm.r16(kCamTargetY)},
                                              {"sp", vm.r16(kCamSpeed)},   {"cx", vm.r16(kScrollX)},
                                              {"cy", vm.r16(kScrollY)},    {"bf", vm.r16(kCamX)},
                                              {"c1", vm.r16(kCamY)},       {"fr", vm.r16(kCamFraction)}};
    if (const std::uint16_t s = vm.r16(kList)) {
        m["slot"] = s;
        m["pc"] = vm.r16(s + kSlotPc) | static_cast<std::uint32_t>(vm.mem[s + kSlotPc + 2u]) << 16;
        m["st"] = vm.r16(s + kSlotState);
    }
    return m;
}
// Bytes first..last des Speichers als Hex, wie im Mitschnitt
std::string hex_bytes(const Vm& vm, std::uint16_t first, std::uint16_t last) {
    std::string out;
    for (std::uint32_t a = first; a <= last; ++a) out += evermore::format("{:02X}", vm.mem[a]);
    return out;
}
constexpr std::uint16_t kFlagsFirst = kVarsA + 0x91, kFlagsLast = kVarsA + 0x9B;  // Flags $488-$4DF

// Erster Unterschied zwischen Engine und Mitschnitt, leer bei Gleichheit
std::string compare_tick(const Vm& vm, const TraceTick& t) {
    if (!vm.error.empty()) return vm.error;
    const auto e = engine_view(vm);
    for (const auto& [key, val] : t.v) {
        if (key == "c5" || key == "c7" || key == "a5" || key == "a7" || key == "a9") continue;
        const auto it = e.find(key);
        if (it == e.end() || it->second != val)
            return evermore::format("Bild {}: {} = {:X} statt {:X}", t.frame, key, it == e.end() ? 0u : it->second,
                                    val);
    }
    const std::string flags = hex_bytes(vm, kFlagsFirst, kFlagsLast);
    if (flags != t.flags) return evermore::format("Bild {}: Flags {} statt {}", t.frame, flags, t.flags);
    // Den Zufall ($0133-$013A) ziehen im Original je Takt auch Figuren und Karte, ein- bis viermal (Mitschnitt,
    // rng=). Die VM allein kann ihn daher nicht treffen; der Blitz bekommt ihn als Parameter.
    return {};
}
}  // namespace

namespace {
// Flag $495 (Start) in der Zeile: $22EA ist das zweite Byte der Flags
bool start_flag(const TraceTick& t) {
    return t.flags.size() >= 4 && (std::stoul(t.flags.substr(2, 2), nullptr, 16) & 0x20);
}

// Titelszene (BootScene mit Skript-VM, Karte und Objekten) Takt für Takt gegen einen Mitschnitt. Zeile k des
// Mitschnitts ist der Stand am Anfang von Takt k + 1, also nach Takt k: in der Szene Bild k + 506. Start in Bild F
// des Mitschnitts (SOE_INPUT) setzt Flag $495 am Anfang eines Durchlaufs (Zeile k); in der Szene ist das das Ende
// des Schritts zu Bild k + 506.
void run_title_trace(const std::string& rom_dir, const std::string& trace_dir, int start_frame,
                     const std::function<void(const BootScene&)>& at_handover = {}) {
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("keine Europa-ROM");
    const std::string path = rom_dir + "/../title/" + trace_dir + "/script.txt";
    const std::vector<TraceTick> trace = load_trace(path);
    if (trace.size() < 3) return skip("kein Mitschnitt " + path + " (secret-of-evermore-re/docs/title.md)");

    constexpr int kTickToFrame = 506;
    // Welcher Durchlauf den Druck sieht, hängt im Original davon ab, wo im Bild der Durchlauf beginnt (ab dem Blitz
    // überspannen die Durchläufe Bildgrenzen). Maßgeblich ist daher die erste Zeile ab Bild F mit Flag $495.
    int press_frame = -1;
    for (std::size_t i = 0; start_frame > 0 && i < trace.size(); ++i)
        if (trace[i].frame >= start_frame && start_flag(trace[i])) {
            press_frame = static_cast<int>(i) + kTickToFrame;
            break;
        }
    check(start_frame == 0 || press_frame > 0, trace_dir + ": Start-Flag $495 im Mitschnitt gefunden");
    if (start_frame > 0 && press_frame < 0) return;
    const BootData data = extract_boot(rom);
    BootScene scene(data, rom);
    std::size_t k = 1;
    std::string bad;
    for (; k < trace.size() && bad.empty(); ++k) {
        const int target = static_cast<int>(k) + kTickToFrame;
        while (scene.frame() < target) {
            scene.step(scene.frame() + 1 == press_frame ? BootScene::kPadStart : 0);
        }
        if (scene.title_done()) break;  // Kartenschleife verlassen: Übergabe an die nächste Szene
        bad = compare_tick(scene.script(), trace[k]);
    }
    if (k == trace.size()) scene.step();  // der letzte Durchlauf steht im Mitschnitt nicht mehr
    // Nach dem Verlassen: $8EE563 blendet je Bild eine Stufe aus, dann $8F (Abzug mit Start in Bild 2200: ein Bild
    // Warten, F, E .. 1, $8F).
    std::string fade;
    for (int i = 0; i < 21 && scene.title_done() && !scene.title_faded(); ++i) {
        scene.step();
        fade += evermore::format("{:X} ", scene.state().regs.inidisp);
    }
    // Erst wartet das Spiel ein Bild (Leerlaufschleife, dann $80858C), dann F bis 1 und $8F.
    if (start_frame >= 2200) check(fade == "F F E D C B A 9 8 7 6 5 4 3 2 1 8F ", trace_dir + ": Ausblenden " + fade);
    if (at_handover) {
        check(scene.title_faded(), trace_dir + ": Ausblenden fertig, Übergabe erreicht");
        if (scene.title_faded()) at_handover(scene);
    }
    const Vm& vm = scene.script();
    check(vm.error.empty(), "VM ohne Fehler: " + vm.error);
    check(bad.empty(), trace_dir + ": Skriptvariablen, Flags, Kamera und Slot je Takt gleich bis Takt " +
                           std::to_string(k) + (bad.empty() ? "" : ": " + bad));
    // Ende: ohne Start lädt das Spiel danach die Startkarte (Skript $93:E1D4), mit Start kommt kein Durchlauf mehr.
    const bool ends_together = k == trace.size() || (trace[k].v.count("pc") && trace[k].v.at("pc") == 0x93E1D4);
    check(bad.empty() && scene.title_done() && ends_together,
          trace_dir + ": die Titelszene endet im selben Takt wie im Original (Takt " + std::to_string(k + 1) + ")");
}
}  // namespace

EVERMORE_TEST_DATA(script_title_matches_mesen) {
    run_title_trace(rom_dir, "script", 0);
}

EVERMORE_TEST_DATA(script_title_start_in_pan_matches_mesen) {
    run_title_trace(rom_dir, "script_start", 700);
}

EVERMORE_TEST_DATA(script_title_start_in_lightning_matches_mesen) {
    run_title_trace(rom_dir, "script_start1700", 1700);
}

EVERMORE_TEST_DATA(script_title_start_in_copyright_matches_mesen) {
    run_title_trace(rom_dir, "script_start1950", 1950);
}

EVERMORE_TEST_DATA(script_title_start_on_press_start_matches_mesen) {
    run_title_trace(rom_dir, "script_start2200", 2200);
}

// Übergabe an die Namenseingabe: der Abzug des Text-Agents (name/oracle_boy, Start in Bild 2153) zeigt in Bild 2172
// zum ersten Mal $8F; ab 2173 läuft die Namenseingabe (tests/test_name_entry.cpp, kNameFirst). Die Titelszene muss im
// Bild mit $8F denselben Stand haben: Register und die Kartenebenen im VRAM (Sprites und ihre Farben baut die
// Figuren-Engine).
EVERMORE_TEST_DATA(script_title_hands_over_to_name_entry) {
    const std::string want_path = rom_dir + "/../name/oracle_boy/f02172_vram.bin";
    std::ifstream in(want_path, std::ios::binary);
    const std::vector<std::uint8_t> want((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (want.size() != 0x10000) return skip("kein Abzug " + want_path);
    run_title_trace(rom_dir, "script_start2153", evermore::test::kSceneRunStartStep, [&](const BootScene& scene) {
        const PpuState& s = scene.state();
        check(s.regs.inidisp == 0x8F, "Übergabe: Bild abgeschaltet");
        int bad = 0;
        for (std::size_t a = 0; a < 0x1800; ++a) bad += s.vram[a] != want[a];
        for (std::size_t a = 0x4000; a < 0xC000; ++a) bad += s.vram[a] != want[a];
        check(bad == 0,
              "Übergabe: Tilemaps BG1-BG3 und BG-Zeichen gleich dem Abzug (" + std::to_string(bad) + " Bytes anders)");
    });
}

// Schutz vor kaputtem Bytecode: die VM hält mit Fehler an, statt den Takt zu hängen oder fremden Speicher zu
// überschreiben (das Original prüft das nicht).
EVERMORE_TEST(script_guards) {
    {
        MiniRom r;
        r.put(0x938000, {0x04, 0xFD, 0xFF});  // SKIP auf sich selbst
        Vm vm(r.bytes);
        vm.spawn(0);
        vm.tick();
        check(!vm.error.empty(), "Schleife ohne Abgabe hält die VM an: " + vm.error);
    }
    {
        MiniRom r;
        Vm vm(r.bytes);
        for (int i = 0; i < 20; ++i) vm.spawn(0);
        check(vm.error.empty(), "20 Slots frei");
        check(vm.spawn(0) == 0 && !vm.error.empty(), "der 21. Slot schlägt fehl: " + vm.error);
    }
    {
        MiniRom r;
        r.put(0x938000, {0xB3, 0x0B});  // CALL_MULTI_R16 mit 11 Argumenten
        Vm vm(r.bytes);
        vm.spawn(0);
        vm.tick();
        check(!vm.error.empty(), "mehr als 10 Argumente halten die VM an: " + vm.error);
    }
}

namespace {
// Wirt für die gemeinsamen Befehle ohne ROM: schreibt mit, was die Befehle verlangen; Wartestellen halten den Läufer
// an, bis der Test pending() ruft und fortsetzt.
struct MockHost final : ScriptHost {
    Vm* vm = nullptr;
    std::function<void()> pending;
    std::vector<std::string> log;
    ColorFade fade;
    void hold(std::function<void()> then) {
        pending = std::move(then);
        vm->suspend();
    }
    void music(std::uint8_t id) override { log.push_back(evermore::format("music {}", id)); }
    void show_message(std::uint32_t entry) override { log.push_back(evermore::format("message {}", entry)); }
    void sound(std::uint8_t id) override { log.push_back(evermore::format("sound {}", id)); }
    void screen_off(std::function<void()> then) override {
        log.push_back("screen_off");
        hold(std::move(then));
    }
    void wait_frame(std::function<void()> then) override {
        log.push_back("wait_frame");
        hold(std::move(then));
    }
    void clear_window(int w, int h, std::function<void()> then) override {
        log.push_back(evermore::format("clear_window {}x{}", w, h));
        then();
    }
    void text_box() override { log.push_back("text_box"); }
    void show_text(int id) override { log.push_back(evermore::format("show_text {}", id)); }
    void clear_text() override { log.push_back("clear_text"); }
    void open_purse() override { log.push_back("open_purse"); }
    void show_purse(std::uint32_t amount) override { log.push_back(evermore::format("purse {}", amount)); }
    void close_purse() override { log.push_back("close_purse"); }
    void color_fade(const ColorFade& f) override { fade = f; }
    void cycle_colors(const ColorCycle& c) override {
        log.push_back(evermore::format("cycle_colors {} {} {} {}", c.row, c.first, c.length, c.speed));
    }
    void set_layers(std::array<std::uint8_t, 4> v) override {
        log.push_back(evermore::format("layers {:02X} {:02X} {:02X} {:02X}", v[0], v[1], v[2], v[3]));
    }
    void change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()>) override {
        log.push_back(evermore::format("change_map {} {} {}", map, x, y));
    }
};

bool logged(const MockHost& h, const std::string& line) {
    return std::find(h.log.begin(), h.log.end(), line) != h.log.end();
}
}  // namespace

// Unterbrechen und Fortsetzen (Vm::suspend/resume): der Befehl mit Wartestelle macht nach dem Bild weiter, danach der
// Rest seines Slots und der Rest der Liste.
EVERMORE_TEST(script_suspend_resume) {
    MiniRom r;
    r.put(0x938000, {0x55, 0x18, 0x00, 0x00, 0xB1, 0x00});  // CLEAR_TEXT; $2258 = 1; END
    r.put(0x938100, {0x18, 0x02, 0x00, 0xB2, 0x00});        // zweiter Slot: $225A = 2; END
    Vm vm(r.bytes);
    MockHost host;
    host.vm = &vm;
    install_common_ops(vm, host);
    vm.spawn(0);
    vm.spawn(0x100);
    vm.tick();
    check(vm.error.empty(), "kein Fehler: " + vm.error);
    check(vm.suspended() && logged(host, "wait_frame") && !logged(host, "clear_text"),
          "CLEAR_TEXT wartet ein Bild ($80858C)");
    check(vm.r16(kVarsA) == 0 && vm.r16(kVarsA + 2) == 0, "angehalten: weder der Rest des Slots noch Slot 2");
    host.pending();
    vm.resume();
    check(!vm.suspended() && logged(host, "clear_text"), "nach dem Bild schließt das Fenster");
    check(vm.r16(kVarsA) == 1 && vm.r16(kVarsA + 2) == 2, "fortgesetzt: Rest des Slots, dann Slot 2");
}

// Gemeinsame Befehle an kleinem Bytecode: was beim Wirt ankommt und was im Speicher steht.
EVERMORE_TEST(script_common_ops) {
    MiniRom r;
    r.put(0x938000, {0x33, 0x05,                                      // MUSIC 5
                     0x30, 0x07,                                      // SFX 7
                     0x97, 0xB1, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7,  // Farbblende
                     0x47, 0x00, 0x02, 0x03, 0x14, 0x04,              // MSGBOX Fenster 0 an (2, 3), 20x4
                     0x51, 0x09, 0x00,                                // SHOW_TEXT 9 / 3
                     0x82,                                            // Ebenen aus $235B
                     0x22, 0x04, 0x05, 0x32, 0x00});                  // CHANGE_MAP x 4, y 5, Karte 50
    Vm vm(r.bytes);
    MockHost host;
    host.vm = &vm;
    install_common_ops(vm, host);
    for (unsigned i = 0; i < 4; ++i) vm.mem[0x235B + i] = static_cast<std::uint8_t>(0x11 * (i + 1));
    vm.spawn(0);
    vm.tick();
    check(vm.error.empty(), "kein Fehler: " + vm.error);
    check(logged(host, "music 5") && logged(host, "sound 7"), "MUSIC und SFX an den Ton");
    const auto& f = host.fade;
    check(
        f.add_r == 1 && f.add_g == 2 && f.add_b == 3 && f.factor == 4 && f.target == 5 && f.first == 6 && f.count == 7,
        "Farbblende: sieben Ausdrücke in der Reihenfolge des Originals");
    check(logged(host, "clear_window 20x4") && logged(host, "text_box"), "MSGBOX leert erst, dann baut es auf");
    check(vm.r16(kTextWindows + kTextCol) == 2 && vm.r16(kTextWindows + kTextRow) == 3 &&
              vm.r16(kTextWindows + kTextWidth) == 20 && vm.r16(kTextWindows + kTextHeight) == 4 &&
              vm.r16(kTextWindows + kTextFlags) == 0x10,
          "MSGBOX: Felder der Struktur $034D");
    check(logged(host, "show_text 3"), "SHOW_TEXT: Wort / 3 ist die Text-ID");
    check(logged(host, "layers 11 22 33 44"), "$82: Ebenen aus den Skriptvariablen");
    check(vm.suspended() && logged(host, "screen_off") && !logged(host, "change_map 50 32 40"),
          "CHANGE_MAP schaltet erst das Bild ab");
    host.pending();
    vm.resume();
    check(vm.error.empty(), "kein Fehler nach dem Kartenwechsel: " + vm.error);
    check(logged(host, "change_map 50 32 40") && vm.r16(kMap) == 50, "CHANGE_MAP: Karte, Lage in Pixeln, $0ADB");
}

// Calls with arguments ($AF, $B0, $B2, $B4): the called script copies its two locals to $2258 and $225A, the caller
// writes $2258 = 1 after the call. So $2258 tells who ran last.
namespace {
void run_call_with_args(MiniRom& r, std::initializer_list<std::uint8_t> call, std::uint16_t first,
                        const std::string& order) {
    r.put(0x938080, {0x18, 0x00, 0x00, 0x93, 0x00, 0x18, 0x02, 0x00, 0x93, 0x02, 0x00});
    std::vector<std::uint8_t> code(call);
    code.insert(code.end(), {0x18, 0x00, 0x00, 0xB1, 0x00});
    std::copy(code.begin(), code.end(), r.bytes.begin() + (0x938100 & 0x3FFFFF));
    Vm vm(r.bytes);
    MockHost host;
    host.vm = &vm;
    install_common_ops(vm, host);
    vm.spawn(0x100);  // the caller at $93:8100
    vm.tick();
    check(vm.error.empty(), "no error: " + vm.error);
    check(vm.r16(kVarsA + 2) == 7, "the called script sees the second argument");
    check(vm.r16(kVarsA) == first, order);
}
}  // namespace

EVERMORE_TEST(script_call_args_absolute) {
    MiniRom r;  // $AF: two arguments (5, 7), then $93:8080 as for $29
    run_call_with_args(r, {0xAF, 0x02, 0xB5, 0xB7, 0x80, 0x00, 0x00}, 1, "the caller goes on after the child");
}

EVERMORE_TEST(script_call_args_relative) {
    MiniRom r;  // $B2: one byte offset from the command byte, $93:8100 - $80
    run_call_with_args(r, {0xB2, 0x02, 0xB5, 0xB7, 0x80}, 1, "the caller goes on after the child");
}

EVERMORE_TEST(script_call_args_new_slot) {
    MiniRom r;  // $B4: as $07, the child runs later in the same pass
    run_call_with_args(r, {0xB4, 0x02, 0xB5, 0xB7, 0x80, 0x00, 0x00}, 5, "the child runs after the caller");
}

EVERMORE_TEST(script_call_args_sub_script) {
    MiniRom r;  // $B0: entry 1 of the sub-script table at $93:8200
    r.put(0x938008, {0x00, 0x02});
    r.put(0x938203, {0x80, 0x00, 0x00});
    run_call_with_args(r, {0xB0, 0x02, 0xB5, 0xB7, 0x01}, 1, "the caller goes on after the child");
}

// $B6: palette row, first and last color, passes per step. The script goes on behind the fourth operand.
namespace {
void run_cycle_colors(std::initializer_list<std::uint8_t> operands, const std::string& expected) {
    MiniRom r;
    std::vector<std::uint8_t> code = {0xB6};
    code.insert(code.end(), operands.begin(), operands.end());
    code.insert(code.end(), {0x18, 0x00, 0x00, 0xB7, 0x00});  // $2258 = 7, END
    std::copy(code.begin(), code.end(), r.bytes.begin() + (0x938000 & 0x3FFFFF));
    Vm vm(r.bytes);
    MockHost host;
    host.vm = &vm;
    install_common_ops(vm, host);
    vm.spawn(0);
    vm.tick();
    check(vm.error.empty(), "no error: " + vm.error);
    check(host.log == std::vector<std::string>{expected},
          "the host gets " + expected + ", not " + (host.log.empty() ? "nothing" : host.log.front()));
    check(vm.r16(kVarsA) == 7, "the script goes on behind the operands");
}
}  // namespace

EVERMORE_TEST(script_cycle_colors_operands) {
    run_cycle_colors({0xBA, 0xB1, 0xBF, 0xB0}, "cycle_colors 10 1 15 0");  // as on map 37
    run_cycle_colors({0xBF, 0xB1, 0xBE, 0xB5}, "cycle_colors 15 1 14 5");
    run_cycle_colors({0x02, 0x0E, 0x29, 0x31, 0x9A, 0xB2, 0x84, 0x06, 0x00, 0xCB}, "cycle_colors 15 2 5 -5");
}

// The purse beside a dialogue ($9F, $A0, $A1): window record $0435, the money of the area's currency, one frame of
// waiting before it closes.
EVERMORE_TEST(script_purse) {
    MiniRom r;
    r.put(0x938000, {0x9F, 0xA0, 0xA1, 0x00});
    Vm vm(r.bytes);
    MockHost host;
    host.vm = &vm;
    install_common_ops(vm, host);
    vm.mem[kCurrency] = 3;  // the second currency, a byte offset
    vm.w16(kMoney, 30);
    vm.w16(kMoney + 3, 0xD687);
    vm.mem[kMoney + 5] = 0x12;
    vm.spawn(0);
    vm.tick();
    check(vm.error.empty(), "no error: " + vm.error);
    check(host.log == std::vector<std::string>{"open_purse", "purse 1234567", "wait_frame"},
          "window, then the amount, then one frame before it closes");
    const auto field = [&vm](TextField f) { return vm.r16(kSecondTextWindow + f); };
    check(field(kTextCol) == 13 && field(kTextRow) == 20 && field(kTextWidth) == 8 && field(kTextHeight) == 2 &&
              field(kTextLineWidth) == 0x40 && field(kTextPattern) == 0x1F64 && field(kTextFlags) == 0,
          "record $0435 as $8CE9B1 fills it");
    check(field(kTextState) == 3 && vm.r16(kPurseShown) == 1, "open, without a frame, with the coin");
    check(vm.r16(kTextWindows + kTextState) == 0, "the dialogue window is not touched");
    host.pending();
    vm.resume();
    check(vm.error.empty() && host.log.back() == "close_purse", "closed after the frame");
    check(field(kTextState) == 0 && vm.r16(kPurseShown) == 0, "record and coin off");
}

// Setzer mit Halt (timed): Pause 0x80 nn tt und langsame Schrift 0x96 halten an, ohne timed läuft alles durch.
EVERMORE_TEST(script_text_stops) {
    Font f;
    f.height = 2;
    f.columns = 1;
    f.glyphs.resize(kFontGlyphs);
    f.glyphs[0x21].width = 3;
    f.glyphs[0x21].rows[0] = 0xE000;
    const std::vector<std::uint8_t> raw = {'A', 0x80, 0x10, 0x00, 'A', 0x96, 'A', 'A', 0x00};
    const auto fresh = [] {
        TextWindow w;
        w.width = 10;
        w.height = 2;
        return w;
    };
    TextWindow w = fresh();
    TextWriter timed(w, f, raw, {}, true);
    const TextStop first = timed.next();
    check(first == TextStop::Pause && timed.pause_frames() == 8, "Pause: ($0010 >> 1) Durchläufe");
    check(w.glyphs.size() == 1, "vor der Pause steht eine Glyphe");
    std::vector<TextStop> rest;
    for (TextStop s = timed.next(); s != TextStop::End; s = timed.next()) rest.push_back(s);
    // Der Wechsel nach $8CA6C4 folgt auf jedes Zeichen der Zeile, auch auf 0x96 selbst: Halt nach 0x96 und nach dem
    // zweiten Zeichen danach.
    check(rest == std::vector<TextStop>{TextStop::Frame, TextStop::Frame},
          "langsame Schrift: ein Durchlauf je zweitem Zeichen");
    check(w.glyphs.size() == 4, "alle Glyphen gesetzt");
    TextWindow u = fresh();
    TextWriter plain(u, f, raw);
    check(plain.next() == TextStop::End && u.glyphs.size() == 4, "ohne timed kein Halt");
}

namespace {
using actors::w;
// Mini-Karte 4x4 Zellen, alle auf einem Stempel mit Kollisionswort $0010 (Ebene $10), und ein Figurentyp bei $8E:1000:
// +$05 Zustand $0020 (sofort sichtbar), +$0F = 1, +$32 = Animationseintrag $0100 ($C4:0100: Zeiger $1234, Bank $C9).
struct FigureWorld {
    MiniRom rom;
    std::vector<std::uint16_t> cells = std::vector<std::uint16_t>(16, 32);
    std::vector<Stamp> stamps{Stamp{0, 0, 0x0010}};
    FigureWorld() {
        rom.put(0x8EC000 + 0x05, {0x20, 0x00});
        rom.put(0x8EC000 + 0x0F, {0x01, 0x00});
        rom.put(0x8EC000 + 0x32, {0x00, 0x01});
        rom.put(0xC40100, {0x34, 0x12, 0xC9, 0x00});
        rom.put(0xC442D2 + 4, {0x00, 0x02});          // SET_SPRITE-Aktion 4 -> Eintrag $0200
        rom.put(0xC40200, {0x78, 0x56, 0xCA, 0x00});  // Zeiger $5678, Bank $CA
    }
    // Engine mit der Mini-Karte, Listen wie nach dem Kartenlader ($8FB1DA).
    void attach(ActorEngine& engine, Vm& vm) {
        engine.grid = [this] { return CollisionGrid{4, 4, cells, stamps, 32}; };
        engine.reset_map(vm);
    }
};
}  // namespace

EVERMORE_TEST(script_figure_create) {
    FigureWorld world;
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    const std::uint16_t f = engine.create(vm, 0xC000, 24, 40);
    check(vm.error.empty(), "kein Fehler: " + vm.error);
    check(f == actors::kNpcFirst && vm.r16(actors::kFree) == actors::kNpcFirst + actors::kNpcSize,
          "erster freier Block");
    check(
        vm.r16(actors::kChain) == f && vm.r16(f + w(ActorWord::Next)) == actors::kDog && vm.r16(actors::kWaiting) == 0,
        "vorn in der Zeichenkette, die wartende Liste bleibt leer");
    check(vm.r16(f + w(ActorWord::Stats)) == 0xC000 && vm.r16(f + w(ActorWord::X)) == 24 &&
              vm.r16(f + w(ActorWord::Y)) == 40,
          "Typ und Lage");
    check(vm.r16(f + w(ActorWord::Level)) == 0x10 && vm.r16(f + w(ActorWord::CellAttr)) == 0x0010,
          "Ebene aus der Zelle");
    check(vm.r16(f + w(ActorWord::CellPos)) == 0x0201 && vm.r16(f + w(ActorWord::Cell)) == 18, "Zelle (1, 2)");
    check(vm.r16(f + w(ActorWord::State)) == 0x0120, "Zustand: $0200 | Typ $0020, dann Bits 8/9 getauscht");
    check(vm.r16(f + 0x00u) == 0x1234 && vm.mem[f + 2] == 0xC9 && vm.mem[f + 5] == 1, "Animationsskript gestartet");
    check(vm.r16(f + w(ActorWord::Attributes)) == 8 && vm.r16(f + w(ActorWord::Palette)) == 0x0808,
          "ohne eigene Palette");
    check(vm.r16(actors::kLastNpc) == f && engine.take_uploads().empty(), "$0341, keine Palette verlangt");
}

// Typsätze unter $2000 liegen in Bank $8E im WRAM-Spiegel (Junge $0A26, Hund $0A70): Felder kommen aus dem Speicher
// der VM, nicht aus der ROM.
EVERMORE_TEST(script_figure_create_wram_record) {
    FigureWorld world;
    constexpr std::uint16_t kRec = 0x1000;
    world.rom.put(0x8E0000 + kRec + 0x0F, {0x55, 0x00});  // dieselbe Adresse in der ROM: darf nicht gelesen werden
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    vm.w16(kRec + 0x05, 0x0020);
    vm.w16(kRec + 0x0F, 0x0007);
    vm.w16(kRec + 0x32, 0x0100);
    const std::uint16_t f = engine.create(vm, kRec, 24, 40);
    check(vm.error.empty(), "kein Fehler: " + vm.error);
    check(vm.r16(f + w(ActorWord::Hp)) == 7, "+$2A aus dem WRAM-Satz (+$0F)");
    check(vm.r16(f + w(ActorWord::State)) == 0x0120, "Zustand aus dem WRAM-Satz (+$05)");
    check(vm.r16(f + 0x00u) == 0x1234 && vm.mem[f + 2] == 0xC9, "Animation aus dem WRAM-Satz (+$32)");
}

EVERMORE_TEST(script_set_sprite) {
    FigureWorld world;
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    const std::uint16_t f = engine.create(vm, 0xC000, 24, 40);
    engine.set_sprite(vm, f, 4, 2);
    check(vm.error.empty(), "kein Fehler: " + vm.error);
    check((vm.r16(f + w(ActorWord::Flags)) & 0x0300) == 0x0200 && (vm.r16(f + w(ActorWord::State)) & 0x0040),
          "Art 2: +$12 Bit 9");
    check(vm.r16(f + 0x00u) == 0x5678 && vm.mem[f + 2] == 0xCA, "Animationseintrag der Aktion");
    vm.w16(f + 0x00u, 0x1111);
    engine.set_sprite(vm, f, 4, 0);
    check(vm.r16(f + 0x00u) == 0x1111, "läuft das Skript schon, startet es nicht neu");
    engine.set_sprite(vm, f, 4, 3);
    check(!vm.error.empty(), "unbekannte Art hält die VM an");
}

EVERMORE_TEST(script_figure_ops) {
    FigureWorld world;
    // TP_ENT_BYTE $3DE5 nach (3, 5) Kacheln; SET_NPC_SCRIPT NPC 1 und NPC 2 (erstes Wort 0); $2258 = 1; END
    world.rom.put(0x938000, {0x42, 0x84, 0xE5, 0x3D, 0x03, 0x05,  //
                             0x3F, 0xB1, 0x40, 0x00, 0x2B, 0x17,  //
                             0x3F, 0xB2, 0x00, 0x00, 0x99, 0x99,  //
                             0x18, 0x00, 0x00, 0xB1, 0x00});
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    engine.create(vm, 0xC000, 0, 0);
    install_actor_ops(vm, engine);
    vm.w16(0x23DB, 0xFFFF);
    vm.spawn(0);
    vm.tick();
    check(vm.error.empty(), "kein Fehler: " + vm.error);
    check(vm.r16(actors::kNpcFirst + w(ActorWord::X)) == 24 && vm.r16(actors::kNpcFirst + w(ActorWord::Y)) == 40,
          "TP_ENT_BYTE: Kacheln mal 8");
    check(vm.r16(0x0EA4) == 0x0040 && vm.r16(0x0EAE) == 0x172B, "SET_NPC_SCRIPT NPC 1");
    check(vm.r16(0x0EA6) == 0 && vm.r16(0x0EB0) == 0xFFFF, "SET_NPC_SCRIPT NPC 2: erstes Wort 0 -> $FFFF");
    check(vm.r16(kVarsA) == 1, "danach geht es hinter beiden Wörtern weiter");
}

// $9B and $9C take one hold off a figure; only $9B frees it when none is left.
EVERMORE_TEST(script_drop_hold) {
    FigureWorld world;
    world.rom.put(0x938000, {0x9C, 0x84, 0xE5, 0x3D, 0x00});
    world.rom.put(0x938100, {0x9B, 0x84, 0xE5, 0x3D, 0x00});
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    const std::uint16_t f = engine.create(vm, 0xC000, 24, 40);
    install_actor_ops(vm, engine);
    vm.w16(f + w(ActorWord::Refs), 2);
    const std::uint16_t free = vm.r16(actors::kFree);
    for (const std::uint16_t left : {std::uint16_t{1}, std::uint16_t{0}}) {
        vm.spawn(0);
        vm.tick();
        check(vm.error.empty(), "no error: " + vm.error);
        check(vm.r16(f + w(ActorWord::Refs)) == left, "one hold less");
        check(vm.r16(actors::kChain) == f && vm.r16(actors::kFree) == free, "the figure stays");
    }
    vm.w16(f + w(ActorWord::Refs), 1);
    vm.spawn(0x100);
    vm.tick();
    check(vm.error.empty() && vm.r16(actors::kChain) != f && vm.r16(actors::kWaiting) == 0,
          "$9B frees it with the last hold");
}

// $92: damage waits on the figure for its next pass. $23D5: no reaction, $23D7: the defence counts.
EVERMORE_TEST(script_damage) {
    FigureWorld world;
    constexpr std::uint16_t kRec = 0x1000, kNoReaction = 0x23D5, kCountDefense = 0x23D7;
    world.rom.put(0x938000, {0x92, 0x84, 0xE5, 0x3D, 0x84, 0xD0, 0x07, 0x00});  // 2000 HP to $3DE5
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    vm.w16(kRec + 0x05, 0x0020);
    vm.w16(kRec + 0x0F, 50);
    vm.w16(kRec + 0x1B, 40);  // defence
    vm.w16(kRec + 0x32, 0x0100);
    const std::uint16_t f = engine.create(vm, kRec, 24, 40);
    install_actor_ops(vm, engine);
    const auto field = [&](ActorWord word) { return vm.r16(f + w(word)); };
    const auto run = [&] {
        vm.w16(f + w(ActorWord::Flags), 0);
        vm.w16(f + w(ActorWord::Field76), 5);
        vm.spawn(0);
        vm.tick();
        check(vm.error.empty(), "no error: " + vm.error);
    };
    run();
    check(field(ActorWord::Field76) == 2005 && field(ActorWord::Flags) == 0x0038,
          "added to what is pending, without a limit, with number and reaction, no pass of delay");
    check(field(ActorWord::Hp) == 50, "HP fall in the next pass");

    vm.w16(kNoReaction, 1);
    vm.w16(kCountDefense, 1);
    run();
    check(field(ActorWord::Field76) == 2005 && field(ActorWord::Flags) == 0x0018, "$23D5: no reaction, full damage");
    check(vm.r16(kNoReaction) == 0 && vm.r16(kCountDefense) == 1, "$23D5 is used up, $23D7 not");

    run();  // 2000 - 40 / 4 = 1990, a roll between three and five quarters of it
    const int rolled = field(ActorWord::Field76) - 5;
    check(rolled >= 1990 * 3 / 4 && rolled <= 1990 * 5 / 4 && rolled != 2000, "$23D7: rolled against the defence");
    check(vm.r16(kCountDefense) == 0 && field(ActorWord::Flags) == 0x0038, "$23D7 is used up");

    vm.w16(kNoReaction, 1);
    vm.w16(kCountDefense, 1);
    vm.w16(f + w(ActorWord::State), field(ActorWord::State) | 0x1000);
    run();
    check(field(ActorWord::Field76) == 5 && field(ActorWord::Flags) == 0, "+$10 bit 12: no damage from scripts");
    vm.w16(f + w(ActorWord::State), field(ActorWord::State) & 0xEFFF);
    vm.w16(f + w(ActorWord::Hp), 0);
    run();
    check(field(ActorWord::Field76) == 5 && field(ActorWord::Flags) == 0, "nothing for a figure without HP");
    check(vm.r16(kNoReaction) == 0 && vm.r16(kCountDefense) == 1, "$23D5 is used up all the same, $23D7 not");
}

// $B9: a push with the collision test, the result is in $23E3.
EVERMORE_TEST(script_push) {
    FigureWorld world;
    world.stamps.push_back(Stamp{0, 0, 0x0020});                                            // another level
    world.cells[2 * 4 + 3] = 40;                                                            // cell (3, 2)
    world.rom.put(0x938000, {0xB9, 0x84, 0xE5, 0x3D, 0x82, 0x04, 0x84, 0xFE, 0xFF, 0x00});  // 4, -2
    world.rom.put(0x938100, {0xB9, 0x84, 0xE5, 0x3D, 0x82, 0x18, 0xB0, 0x00});              // 24, 0
    world.rom.put(0x938200, {0xB9, 0x84, 0xE5, 0x3D, 0xB0, 0xB0, 0x00});                    // 0, 0
    Vm vm(world.rom.bytes);
    ActorEngine engine(world.rom.bytes);
    world.attach(engine, vm);
    const std::uint16_t f = engine.create(vm, 0xC000, 24, 40);
    install_actor_ops(vm, engine);
    vm.w16(kMoveBounds + 4u, 64);
    vm.w16(kMoveBounds + 6u, 64);
    const auto field = [&](ActorWord word) { return vm.r16(f + w(word)); };
    const auto run = [&](std::uint32_t script, std::uint16_t result, int x, int y, const std::string& what) {
        vm.w16(0x23E3, 0x5555);
        vm.spawn(script);
        vm.tick();
        check(vm.error.empty(), "no error: " + vm.error);
        check(vm.r16(0x23E3) == result && field(ActorWord::X) == x && field(ActorWord::Y) == y, what);
    };
    constexpr std::uint16_t kNoCollision = 0x0800, kFixed = 0x0008;
    vm.w16(f + w(ActorWord::State), field(ActorWord::State) | kNoCollision);
    run(0, 1, 28, 38, "free: the figure moves");
    check((field(ActorWord::State) & kNoCollision) == 0, "+$10 bit 11 is off, the push asks for collisions");
    run(0x100, 0, 28, 38, "blocked by another level: it stays");
    vm.w16(f + w(ActorWord::State), field(ActorWord::State) | kFixed);
    run(0, 0, 28, 38, "+$10 bit 3: scripts do not move it");
    run(0x200, 1, 28, 38, "no way at all is always free");
}

// The shop list ($88, $89): item bytes from the table $8CE712 at $0B97 with $FF behind, price words at $0BC7, one kind
// bit per item in $0E6E.
EVERMORE_TEST(script_shop_list) {
    MiniRom r;
    r.put(0x938000, {0x88,                          // SHOP_CLEAR
                     0x89, 0xB0, 0x82, 0x0F,        // item 0, price 15
                     0x89, 0xB8, 0x84, 0x2C, 0x01,  // item 8, price 300
                     0x89, 0x82, 0x30, 0x82, 0x96,  // item $30, price 150
                     0x00});
    r.put(0x938100, {0x89, 0xB0, 0x82, 0x0F, 0x00});  // one more item, the list as it is
    r.put(0x8CE712, {0x11});
    r.put(0x8CE71A, {0x22});
    r.put(0x8CE742, {0x33});
    Vm vm(r.bytes);
    MockHost host;
    host.vm = &vm;
    install_common_ops(vm, host);
    vm.mem[kShopKinds] = vm.mem[kShopKinds + 1] = 0x55;
    vm.spawn(0);
    vm.tick();
    check(vm.error.empty(), "no error: " + vm.error);
    const auto bytes = [&vm](std::uint16_t at, std::size_t n) {
        return std::vector<std::uint8_t>(vm.mem.begin() + at, vm.mem.begin() + at + static_cast<std::ptrdiff_t>(n));
    };
    check(bytes(kShopItems, 4) == std::vector<std::uint8_t>{0x11, 0x22, 0x33, 0xFF}, "items, $FF behind them");
    check(bytes(kShopPrices, 7) == std::vector<std::uint8_t>{15, 0, 0x2C, 0x01, 150, 0, 0}, "price words");
    check(vm.r16(kShopKinds) == 0x000E, "cleared, then one bit for each of the three kinds");

    // A full list: 47 items fill $0B97 to $0BC5. The original has no check, so the next $FF lands on the first price.
    constexpr unsigned kRoom = kShopPrices - kShopItems - 1;
    for (unsigned i = 0; i < kRoom; ++i) vm.mem[kShopItems + i] = 0x01;
    vm.mem[kShopItems + kRoom] = 0xFF;
    vm.spawn(0x100);
    vm.tick();
    check(vm.error.empty(), "no error: " + vm.error);
    check(bytes(kShopPrices - 2, 4) == std::vector<std::uint8_t>{0x01, 0x11, 0xFF, 0},
          "the 48th item ends the list in the first price");
    check(vm.r16(kShopPrices + 2 * kRoom) == 15, "its price stands at index 47");

    // No $FF anywhere near: stop instead of writing through the memory.
    for (unsigned i = 0; i < 0x200; ++i) vm.mem[kShopItems + i] = 0;
    vm.spawn(0x100);
    vm.tick();
    check(!vm.error.empty(), "a list without an end stops the script");
}

EVERMORE_TEST(script_unhide_text) {
    MiniRom r;
    r.put(0x938000, {0x80, 0x00});
    for (const std::uint16_t timer : {std::uint16_t{0x8000}, std::uint16_t{0x8003}}) {
        Vm vm(r.bytes);
        MockHost host;
        host.vm = &vm;
        install_common_ops(vm, host);
        vm.w16(kMessageTimer, timer);
        vm.spawn(0);
        vm.tick();
        check(vm.error.empty() && vm.r16(kMessageTimer) == (timer & 0x7FFF), "UNHIDE_TEXT löscht Bit 15");
        check(host.log.size() == (timer == 0x8000 ? 0u : 1u), "eine angehaltene Meldung kommt wieder");
    }
}

// Meldungen am unteren Rand ($52, $8CC7F9): anstellen, 120 Durchläufe zeigen, schließen, dann die nächste.
EVERMORE_TEST(script_messages) {
    MiniRom r;
    Vm vm(r.bytes);
    MockHost host;
    host.vm = &vm;
    queue_message(vm, host, 3004);
    queue_message(vm, host, 3006);  // ersetzt die erste, noch nicht gezeigte
    check(step_messages(vm) == MessageStep::Show && vm.r16(kMessageTimer) == 0x78, "erste Meldung, 120 Durchläufe");
    show_current_message(vm, host);
    check(host.log.back() == "message 3006", "$52 ohne offenes Fenster räumt die Warteschlange vorher ($8CC8B9)");
    int quiet = 0;
    while (step_messages(vm) == MessageStep::None && quiet < 500) ++quiet;
    check(quiet == 0x77, "nach 119 stillen Durchläufen schließt sie");
    check(step_messages(vm) == MessageStep::None, "Warteschlange leer");
}

// Beben ($9098AA) an zwei Durchläufen des Originals (secret-of-evermore-re tools/mesen/intro_rng_watch.lua, Bild
// 15424/15425): Zufallswörter $0133-$0139 und Übertrag vor dem Zug, Versatz aus dem Vorspann-Mitschnitt (cx - bf,
// cy - c1).
EVERMORE_TEST(shake_offsets_like_original) {
    const std::vector<std::uint8_t> none;
    struct Case {
        std::array<std::uint16_t, 4> rng;
        bool carry;
        std::int16_t x, y;
    };
    constexpr Case kCases[] = {{{0x960F, 0xE092, 0x833E, 0xE907}, false, 2, 3},
                               {{0xF118, 0x6EF0, 0x61F3, 0xFF05}, true, -3, -2}};
    for (const Case& c : kCases) {
        script::Vm vm{Bytes(none)};
        for (std::size_t i = 0; i < c.rng.size(); ++i)
            vm.w16(static_cast<std::uint16_t>(script::kRng + 2 * i), c.rng[i]);
        vm.w16(script::kShakeOn, 1);
        vm.w16(script::kShakeAmount, 4);
        vm.w16(script::kShakeAmount + 2u, 4);
        script::shake_camera(vm, c.carry);
        const auto x = static_cast<std::int16_t>(vm.r16(script::kShakeX));
        const auto y = static_cast<std::int16_t>(vm.r16(script::kShakeY));
        check(x == c.x && y == c.y, evermore::format("Beben {}/{} (Original {}/{})", x, y, c.x, c.y));
    }
}

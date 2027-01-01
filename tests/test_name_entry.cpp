// Namenseingabe (engine/scene/name_entry): der PpuState der Szene Bild für Bild gegen einen Mesen-Abzug desselben
// Laufs wie das Slice-Orakel (RAM mit Nullen, Controller an Port 1, SRAM leer, dieselben Eingaben: START im Titel,
// "Boy" eintippen, START). Abzug: secret-of-evermore-re tools/text_name_dump.py (title_dump.lua mit den Eingaben
// des Orakels), abgelegt unter <rom-ordner>/../name/oracle_boy/ (regs.txt, cgram.bin, oam.bin je Bild, vram.txt
// mit FNV-1a je Bild, fNNNNN_*.bin an einzelnen Bildern). Die Szene startet mit dem Stand am Anfang von Bild 2173
// (Ende des Titels) und läuft bis 2620 (Helligkeit 1 in 2619, schwarz ab 2620; danach übernimmt der Vorspann).
// Verglichen werden je Bild Register, CGRAM und OAM ab 2174 und das VRAM ab 2189: in 2174-2188 zeichnet das Spiel
// Fenster und Texte so schnell, wie die CPU rechnet (Zwangsaustastung, unsichtbar), die Szene schreibt den Endstand
// im ersten Bild.
#include "os_compat.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "core/format.h"

#include "check.h"
#include "game/menu_stages.h"
#include "game_support.h"
#include "rom/rom_check.h"
#include "save/sram.h"
#include "scene/load_confirm_snes.h"
#include "scene/load_menu_snes.h"
#include "scene/name_entry_snes.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;

namespace {

constexpr int kNameFirst = 2173, kNameVramFrom = 2189;

// START im Titel wie in allen Szenenläufen (tests/support.h, Schritt kSceneRunStartStep, zwei Bilder).
std::string start_keys() {
    return evermore::format("{}:start,{}:start", evermore::test::kSceneRunStartStep,
                            evermore::test::kSceneRunStartStep + evermore::test::kStartHeldSteps - 1);
}

// Eingaben des Orakels als Schritte des Szenenlaufs (eine Taste je Bild): die Zeilen von trace.csv als SOE_INPUT
// eingespielt, der Lauf liegt deshalb ein Bild hinter dem Slice-Orakel (tests/support.h, kTraceInputLead). Keine
// Spieldaten.
const std::string kInputsBoy =
    start_keys() +
    ",2289:up,2290:up,2297:up,2298:up,2305:up,2306:left,2313:left,2314:left,2321:left,"
    "2322:left,2329:left,2330:left,2337:left,2338:left,2345:left,2346:left,2353:left,2354:left,2361:left,2362:left,"
    "2369:left,2370:left,2377:left,2378:left,2385:left,2386:left,2393:left,2394:left,2401:left,2402:left,2409:left,"
    "2410:left,2417:left,2418:left,2425:left,2426:b,2427:down,2428:down,2435:down,2436:right,2443:right,2444:right,"
    "2451:right,2452:right,2459:right,2460:right,2467:right,2468:right,2475:right,2476:right,2483:right,2484:right,"
    "2491:right,2492:right,2499:right,2500:right,2507:right,2508:right,2515:right,2516:right,2523:right,2524:right,"
    "2531:right,2532:b,2533:down,2534:left,2541:left,2542:left,2549:left,2550:left,2557:left,2558:left,2565:left,"
    "2566:left,2573:left,2574:left,2581:left,2582:left,2589:left,2590:b,2600:start,2601:start";

// Zweiter Lauf, alle übrigen Wege: START mit leerem Namen (Mosaik), RECHTS 41 Bilder gehalten (Wiederholung, Umlauf
// von OK auf A), drei Zeichen, zweimal Y, hoch mit Umlauf, 21-mal B bis der Name voll ist, mit dem Raster auf
// "Löschen" und B, dann auf OK und B.
std::string inputs_ext() {
    std::string s = start_keys() + ",2295:start";
    for (int f = 2400; f <= 2440; ++f) s += "," + std::to_string(f) + ":right";
    s += ",2460:b,2470:b,2480:b,2490:y,2500:y,2510:up,2520:up,2530:left";
    for (int k = 0; k <= 20; ++k) s += "," + std::to_string(2540 + 6 * k) + ":b";
    s += ",2680:down";
    for (int k = 0; k <= 10; ++k) s += "," + std::to_string(2690 + 10 * k) + ":right";
    return s + ",2800:b,2810:right,2820:b";
}

std::map<int, std::uint16_t> parse_inputs(const std::string& s) {
    const std::map<std::string, unsigned> bits = {
        {"b", 0x8000},    {"y", 0x4000},     {"select", 0x2000}, {"start", 0x1000}, {"up", 0x0800}, {"down", 0x0400},
        {"left", 0x0200}, {"right", 0x0100}, {"a", 0x0080},      {"x", 0x0040},     {"l", 0x0020},  {"r", 0x0010}};
    std::map<int, std::uint16_t> out;
    std::stringstream in(s);
    std::string item;
    while (std::getline(in, item, ',')) {
        const size_t c = item.find(':');
        out[std::stoi(item.substr(0, c))] |= static_cast<std::uint16_t>(bits.at(item.substr(c + 1)));
    }
    return out;
}

std::vector<std::uint8_t> slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(f), {});
}

struct NameDump {
    std::map<int, std::vector<unsigned>> regs;
    std::map<int, std::uint32_t> vram_hash;
    std::vector<std::uint8_t> cgram, oam;  // ab Bild 1, je Bild 512 bzw. 544 Byte
};

bool load_dump(const std::string& dir, NameDump& o) {
    std::ifstream regs(dir + "/regs.txt");
    if (!regs) return false;
    std::string line;
    while (evermore::test::read_line(regs, line)) {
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
    o.cgram = slurp(dir + "/cgram.bin");
    o.oam = slurp(dir + "/oam.bin");
    return !o.regs.empty();
}

std::vector<unsigned> reg_list(const PpuRegs& r) {
    auto u16 = [](std::int16_t v) { return static_cast<unsigned>(static_cast<std::uint16_t>(v)); };
    return {r.inidisp,  r.obsel,       r.bgmode,      r.mosaic,   r.bgsc[0],  r.bgsc[1],  r.bgsc[2],  r.bgsc[3],
            r.bg12nba,  r.bg34nba,     r.hofs[0],     r.hofs[1],  r.hofs[2],  r.hofs[3],  r.vofs[0],  r.vofs[1],
            r.vofs[2],  r.vofs[3],     r.m7sel,       u16(r.m7a), u16(r.m7b), u16(r.m7c), u16(r.m7d), u16(r.m7x),
            u16(r.m7y), u16(r.m7hofs), u16(r.m7vofs), r.w12sel,   r.w34sel,   r.wobjsel,  r.wh0,      r.wh1,
            r.wh2,      r.wh3,         r.wbglog,      r.wobjlog,  r.tm,       r.ts,       r.tmw,      r.tsw,
            r.cgwsel,   r.cgadsub,     r.fixed_color, r.setini};
}

PpuRegs regs_from(const std::vector<unsigned>& v) {
    PpuRegs r;
    size_t i = 0;
    auto n = [&]() { return i < v.size() ? v[i++] : 0u; };
    auto b = [&]() { return static_cast<std::uint8_t>(n()); };
    auto s = [&]() { return static_cast<std::int16_t>(static_cast<std::uint16_t>(n())); };
    r.inidisp = b();
    r.obsel = b();
    r.bgmode = b();
    r.mosaic = b();
    for (auto& x : r.bgsc) x = b();
    r.bg12nba = b();
    r.bg34nba = b();
    for (auto& x : r.hofs) x = static_cast<std::uint16_t>(n());
    for (auto& x : r.vofs) x = static_cast<std::uint16_t>(n());
    r.m7sel = b();
    r.m7a = s();
    r.m7b = s();
    r.m7c = s();
    r.m7d = s();
    r.m7x = s();
    r.m7y = s();
    r.m7hofs = s();
    r.m7vofs = s();
    r.w12sel = b();
    r.w34sel = b();
    r.wobjsel = b();
    r.wh0 = b();
    r.wh1 = b();
    r.wh2 = b();
    r.wh3 = b();
    r.wbglog = b();
    r.wobjlog = b();
    r.tm = b();
    r.ts = b();
    r.tmw = b();
    r.tsw = b();
    r.cgwsel = b();
    r.cgadsub = b();
    r.fixed_color = static_cast<std::uint16_t>(n());
    r.setini = b();
    return r;
}

std::uint32_t fnv_hash(const std::vector<std::uint8_t>& d) {
    std::uint32_t h = 0x811C9DC5u;
    for (std::uint8_t c : d) h = (h ^ c) * 0x01000193u;
    return h;
}

std::vector<std::uint8_t> load_rom_eu(const std::string& rom_dir) {
    std::vector<std::uint8_t> rom;
    const std::string p = rom_dir + "/Secret of Evermore (Europe).sfc";
    load_rom(std::wstring(p.begin(), p.end()), rom);
    return rom;
}

}  // namespace

EVERMORE_TEST_DATA(name_entry_data) {
    const auto rom = load_rom_eu(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const NameEntryData d = extract_name_entry(rom);
    check(d.chars.size() == 72 && d.chars[71] == 0x7E && d.chars[70] == 0x7F, "Zeichenraster: 72 Zeichen, Löschen, OK");
    check(d.default_boy.empty() && d.default_dog.empty(), "Vorgabenamen leer (Titel und Skriptaufruf)");
    check(d.grid_cursor.size() == 4 && d.name_cursor.size() == 1 && d.name_block.size() == 128, "Cursor-Metasprites");
}

namespace {

// Vergleicht Bild für Bild mit einem Abzug und zählt Abweichungen je Art.
struct Compare {
    NameDump& o;
    int frames = 0, bad_regs = 0, bad_cg = 0, bad_oam = 0, bad_vram = 0, first_bad = 0;
    std::string first_what;

    void frame(int f, const PpuState& s, bool vram) {
        ++frames;
        auto note = [&](int& counter, const char* what) {
            if (counter++ == 0 && !first_bad) {
                first_bad = f;
                first_what = what;
            }
        };
        if (!o.regs.count(f) || reg_list(s.regs) != o.regs[f]) note(bad_regs, "Register");
        const size_t co = static_cast<size_t>(f - 1) * 512, oo = static_cast<size_t>(f - 1) * 544;
        bool cg_ok = co + 512 <= o.cgram.size(), oam_ok = oo + 544 <= o.oam.size();
        for (int i = 0; cg_ok && i < 256; ++i)
            cg_ok = (o.cgram[co + 2 * i] | o.cgram[co + 2 * i + 1] << 8) == s.cgram[i];
        for (int i = 0; oam_ok && i < 544; ++i) oam_ok = o.oam[oo + i] == s.oam[i];
        if (!cg_ok) note(bad_cg, "CGRAM");
        if (!oam_ok) note(bad_oam, "OAM");
        if (vram && (!o.vram_hash.count(f) || fnv_hash(s.vram) != o.vram_hash[f])) note(bad_vram, "VRAM");
    }

    void report(const std::string& name, const std::string& progress_key) {
        check(bad_regs == 0, name + ": Register gleich in allen Bildern (" + std::to_string(bad_regs) + " abweichend)");
        check(bad_cg == 0, name + ": CGRAM gleich in allen Bildern (" + std::to_string(bad_cg) + " abweichend)");
        check(bad_oam == 0, name + ": OAM gleich in allen Bildern (" + std::to_string(bad_oam) + " abweichend)");
        check(bad_vram == 0,
              name + ": VRAM gleich in den verglichenen Bildern (" + std::to_string(bad_vram) + " abweichend)");
        if (first_bad) std::printf("  erste Abweichung: Bild %d, %s\n", first_bad, first_what.c_str());
        const int ok = frames - std::max({bad_regs, bad_cg, bad_oam, bad_vram});
        evermore::test::progress(progress_key, ok, frames);
    }
};

// Stand am Anfang von Bild `at` aus den Einzelabzügen fNNNNN_*.bin.
bool start_state(const std::string& dir, NameDump& o, int at, PpuState& start) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "/f%05d_", at);
    start.vram = slurp(dir + buf + "vram.bin");
    const auto cg = slurp(dir + buf + "cgram.bin");
    const auto oam = slurp(dir + buf + "oam.bin");
    if (start.vram.size() != 0x10000 || cg.size() != 512 || oam.size() != 544 || !o.regs.count(at)) return false;
    for (int i = 0; i < 256; ++i) start.cgram[i] = static_cast<std::uint16_t>(cg[2 * i] | cg[2 * i + 1] << 8);
    for (int i = 0; i < 544; ++i) start.oam[i] = oam[i];
    start.regs = regs_from(o.regs[at]);
    return true;
}

void run_case(const std::string& rom_dir, const std::string& name, const std::string& input_list, int last,
              const std::string& expect) {
    const std::string dir = rom_dir + "/../name/" + name;
    NameDump o;
    if (!load_dump(dir, o)) return evermore::test::skip("Abzug " + dir + " fehlt (tools/text_name_dump.py)");
    PpuState start;
    if (!start_state(dir, o, kNameFirst, start)) return check(false, name + ": Startzustand im Abzug vollständig");
    const auto rom = load_rom_eu(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const NameEntryData d = extract_name_entry(rom);
    NameEntryScene scene(d, start, kNameFirst);
    const auto inputs = parse_inputs(input_list);
    Compare cmp{o};
    std::uint8_t black = 0;  // Helligkeit im letzten Bild
    while (!scene.done() && scene.frame() <= last) {
        const int in_frame = scene.frame();
        scene.step(inputs.count(in_frame) ? inputs.at(in_frame) : 0);
        const int f = scene.frame();
        if (f == last) black = scene.state().regs.inidisp;
        if (f >= last) continue;  // im letzten Bild schreibt schon die nächste Szene; dort zählt nur das Schwarz
        cmp.frame(f, scene.state(), f >= kNameVramFrom);
    }
    check(black == 0x8F && o.regs.count(last) && !o.regs[last].empty() && o.regs[last][0] == 0x8F,
          name + ": Bild " + std::to_string(last) + " schwarz (Zwangsaustastung) wie im Orakel");
    check(scene.done() && scene.frame() == last + 1,
          name + ": fertig ein Bild danach (" + std::to_string(last + 1) + "), Stand " + std::to_string(scene.frame()));
    check(scene.name() == std::vector<std::uint8_t>(expect.begin(), expect.end()),
          name + ": eingegebener Name " + expect);
    cmp.report(name, "name_entry_frames_" + name);
}

// Lademenü: Titel mit zwei gültigen Plätzen (0 und 2, zuletzt benutzt 2, Platz 0 mit LV 12, HP 345, Exp 67890),
// <rom-ordner>/../save/menu_a.srm. Abzüge: tools/text_name_dump.py --sram menu_a.srm mit den Eingaben des Falls.
struct MenuCase {
    std::string dir;
    Sram sram;
    NameDump dump;
    PpuState start;
    std::vector<std::uint8_t> rom;
};

// Lädt Abzug, Stand und ROM; false mit skip(), wenn Daten fehlen.
bool load_menu_case(const std::string& rom_dir, const std::string& dump, MenuCase& c) {
    c.dir = rom_dir + "/../save/" + dump;
    try {
        c.sram = load_sram(rom_dir + "/../save/menu_a.srm");
    } catch (const std::runtime_error&) {
        evermore::test::skip(rom_dir + "/../save/menu_a.srm fehlt");
        return false;
    }
    if (!load_dump(c.dir, c.dump) || !start_state(c.dir, c.dump, kNameFirst, c.start)) {
        evermore::test::skip("Abzug " + c.dir + " fehlt (tools/text_name_dump.py --sram)");
        return false;
    }
    c.rom = load_rom_eu(rom_dir);
    if (c.rom.empty()) check(false, "Europa-ROM geladen");
    return !c.rom.empty();
}

}  // namespace

EVERMORE_TEST_DATA(name_entry_oracle_boy) {
    run_case(rom_dir, "oracle_boy", kInputsBoy, 2620, "Boy");
}

EVERMORE_TEST_DATA(name_entry_oracle_ext) {
    run_case(rom_dir, "oracle_ext", inputs_ext(), 2840, "Gfffffffffffffff");
}

EVERMORE_TEST_DATA(name_entry_sounds) {
    const auto data = evermore::test::game_data(rom_dir);
    if (!data) return evermore::test::skip("European ROM missing");
    const PpuState start;
    evermore::test::SoundLog sound;
    game::GameSetup setup;
    setup.sound = &sound;
    game::Game boy(*data, std::make_unique<game::NameStage>(*data, start, 0, NameEntryScene::From::Title, 0), setup);
    NameEntryState dog(data->name_entry(), 0, NameEntryState::Who::Dog, NameEntryState::From::Field);

    // Both PAL menus call $8C8662: $8CBC5A/$8CBC7D/$8CBCA1/$8CBCC9 for movement,
    // $8CBD13 for letters, $8CBD30 for deletion and $8CBD57 for confirmation.
    struct Tap {
        Pad pad;
        std::uint8_t effect;
    };
    std::map<int, Tap> taps{{140, {Pad::Start, 0x12}}, {165, {Pad::X, 0}},        {168, {Pad::Up, 0x03}},
                            {171, {Pad::Down, 0x03}},  {175, {Pad::Y, 0x3F}},     {185, {Pad::Left, 0x03}},
                            {195, {Pad::B, 0x3F}},     {205, {Pad::Right, 0x03}}, {215, {Pad::Right, 0x03}},
                            {225, {Pad::B, 0x40}},     {235, {Pad::Y, 0x3F}},     {420, {Pad::Left, 0x03}},
                            {430, {Pad::Start, 0x12}}};
    // The full field still sounds when a letter is refused.
    for (int i = 0; i < 28; ++i) taps.emplace(250 + 6 * i, Tap{Pad::B, 0x40});

    std::vector<SoundCommand> expected;
    std::vector<SoundCommand> dog_sounds;
    const auto keys = game::KeyMap::defaults();
    for (int frame = 0; frame < 440; ++frame) {
        const auto tap = taps.find(frame);
        const int key = tap == taps.end() ? -1 : keys.keys(tap->second.pad).front();
        boy.update([key](int vk) { return vk == key; }, 1);
        const Pad dog_pad = frame == 430 ? Pad::B : tap == taps.end() ? Pad{} : tap->second.pad;
        dog.step(static_cast<std::uint16_t>(dog_pad));
        const auto previous = taps.find(frame - 1);
        const std::uint8_t effect = previous == taps.end() ? 0 : previous->second.effect;
        if (dog.sound() != 0) dog_sounds.push_back({frame, kSoundSfx, static_cast<std::uint8_t>(dog.sound())});
        if (effect != 0) expected.push_back({frame, kSoundSfx, effect});
    }
    check(dog.name() == std::vector<std::uint8_t>(14, 'A'), "Dog layout refuses additional letters");
    check(dog_sounds == expected, "Dog emits each effect once, on its input frame");
    check(sound.commands == expected, "Boy forwards each effect once, on its input frame");
}

EVERMORE_TEST(menu_number_groups_thousands) {
    check(menu_number(0) == std::vector<std::uint8_t>{'0'}, "0 als \"0\"");
    check(menu_number(67890) == std::vector<std::uint8_t>{'6', '7', ',', '8', '9', '0'}, "67,890");
    check(menu_number(1234567)[1] == ',' && menu_number(999).size() == 3, "Komma alle drei Stellen");
}

// Wege (save/menu_a): hoch mit Umlauf, runter, B auf leerem Platz (Mosaik), RUNTER 41 Bilder gehalten, runter auf
// "New Game", B, weiter in die Namenseingabe. Das Menü baut in 2172-2181 auf (VRAM ab 2182 verglichen), die
// Namenseingabe in 2508-2522 (VRAM ab 2523).
namespace {

std::string inputs_menu() {
    std::string s = start_keys() + ",2300:up,2310:up,2320:up,2330:up,2340:down,2350:down,2360:down,2370:b";
    for (int f = 2400; f <= 2440; ++f) s += "," + std::to_string(f) + ":down";
    return s + ",2470:down,2490:b";
}

}  // namespace

EVERMORE_TEST_DATA(load_menu_new_game) {
    MenuCase c;
    if (!load_menu_case(rom_dir, "menu_a", c)) return;
    const NameEntryData base = extract_name_entry(c.rom);
    const LoadMenuData data = extract_load_menu(c.rom);
    const auto inputs = parse_inputs(inputs_menu());
    Compare cmp{c.dump};
    LoadMenuScene menu(base, data, c.sram, c.start, kNameFirst);
    check(menu.cursor() == 2, "Lademenü: Cursor beginnt auf dem zuletzt benutzten Platz");
    while (!menu.done() && menu.frame() < 2600) {
        const int in_frame = menu.frame();
        menu.step(inputs.count(in_frame) ? inputs.at(in_frame) : 0);
        cmp.frame(menu.frame(), menu.state(), menu.frame() >= 2182 && menu.frame() < 2508);
    }
    check(menu.done() && menu.choice() == LoadMenuScene::Choice::NewGame && menu.frame() == 2509,
          "Lademenü: \"New Game\" gewählt, Namenseingabe ab Bild 2509 (Stand " + std::to_string(menu.frame()) + ")");
    NameEntryScene name(base, menu.state(), menu.frame(), NameEntryScene::Who::Boy, NameEntryScene::From::LoadMenu);
    while (name.frame() < 2700) {
        name.step(0);
        cmp.frame(name.frame(), name.state(), name.frame() >= 2523);
    }
    cmp.report("Lademenü und Namenseingabe", "load_menu_frames");
}

// Zweiter Abzug (save/menu_b): START, B in 2300 auf dem gültigen Platz 2, Ausblenden bis zur Ladefrage, die ab 2318
// aufbaut (VRAM bis 2317 verglichen).
namespace {

// Titel mit Spielstand bis in die Ladefrage (B in 2300 auf Platz 2) und die Ladefrage selbst bis zu ihrem Ende oder
// bis Bild `until`; verglichen wird Bild für Bild, das VRAM außer in den Aufbaubildern und ab `confirm_vram_end`.
struct ConfirmRun {
    std::unique_ptr<NameEntryData> base;
    std::unique_ptr<LoadMenuData> menu;
    std::unique_ptr<LoadConfirmData> confirm_data;
    std::unique_ptr<LoadConfirmScene> confirm;
};

bool run_to_confirm_end(MenuCase& c, Compare& cmp, const std::string& input_list, int until, int confirm_vram_end,
                        ConfirmRun& r, int compare_end = 99999) {
    r.base = std::make_unique<NameEntryData>(extract_name_entry(c.rom));
    r.menu = std::make_unique<LoadMenuData>(extract_load_menu(c.rom));
    r.confirm_data = std::make_unique<LoadConfirmData>(extract_load_confirm(c.rom));
    const auto inputs = parse_inputs(input_list);
    auto input = [&](int f) { return inputs.count(f) ? inputs.at(f) : std::uint16_t{0}; };
    LoadMenuScene load(*r.base, *r.menu, c.sram, c.start, kNameFirst);
    while (!load.done() && load.frame() < 2400) {
        load.step(input(load.frame()));
        cmp.frame(load.frame(), load.state(), load.frame() >= 2182 && load.frame() < 2318);
    }
    check(load.done() && load.choice() == LoadMenuScene::Choice::Load && load.cursor() == 2 && load.frame() == 2319,
          "Lademenü: Platz 3 gewählt, Ladefrage ab Bild 2319 (Stand " + std::to_string(load.frame()) + ")");
    // Plätze der Sprite-Engine aus dem WRAM in 2320 (bis 2322 unbenutzt).
    const auto wram = slurp(c.dir + "/f02320_wram.bin");
    if (wram.size() != 0x20000) {
        evermore::test::skip(c.dir + "/f02320_wram.bin fehlt (tools/text_name_dump.py --sram --dump 2320)");
        return false;
    }
    r.confirm = std::make_unique<LoadConfirmScene>(*r.base, *r.confirm_data, c.rom, c.sram, load.cursor(), load.state(),
                                                   load.frame());
    r.confirm->restore_sprites(wram);
    while (!r.confirm->done() && r.confirm->frame() < until) {
        r.confirm->step(input(r.confirm->frame()));
        const int f = r.confirm->frame();
        if (f < compare_end) cmp.frame(f, r.confirm->state(), f >= 2325 && f < confirm_vram_end);
    }
    return true;
}

}  // namespace

EVERMORE_TEST_DATA(load_menu_load) {
    MenuCase c;
    if (!load_menu_case(rom_dir, "menu_b", c)) return;
    Compare cmp{c.dump};
    ConfirmRun r;
    if (!run_to_confirm_end(c, cmp, start_keys() + ",2300:b", 2360, 9999, r)) return;
    check(r.confirm->choice() == LoadConfirmScene::Choice::None, "Ladefrage: ohne Taste keine Wahl");
    cmp.report("Lademenü und Ladefrage", "load_menu_frames_load");
}

// "No" (save/menu_c): runter in 2345, B in 2355, Ausblenden bis schwarz in 2373, das Menü baut neu auf (VRAM ab 2381
// verglichen), Cursor bleibt auf Platz 2.
EVERMORE_TEST_DATA(load_confirm_no) {
    MenuCase c;
    if (!load_menu_case(rom_dir, "menu_c", c)) return;
    Compare cmp{c.dump};
    ConfirmRun r;
    if (!run_to_confirm_end(c, cmp, start_keys() + ",2300:b,2345:down,2355:b", 2480, 2373, r)) return;
    check(r.confirm->done() && r.confirm->choice() == LoadConfirmScene::Choice::No && r.confirm->frame() == 2374,
          "Ladefrage: Nein, fertig in Bild 2374 (Stand " + std::to_string(r.confirm->frame()) + ")");
    LoadMenuScene again(*r.base, *r.menu, c.sram, r.confirm->state(), r.confirm->frame(), r.confirm->logic().slot());
    while (again.frame() < 2480) {
        again.step(0);
        cmp.frame(again.frame(), again.state(), again.frame() >= 2381);
    }
    check(again.cursor() == 2 && !again.done(), "Lademenü wieder da, Cursor auf Platz 2");
    cmp.report("Ladefrage, Nein", "load_confirm_frames_no");
}

// "Yes" (save/menu_d): B in 2350, Ausblenden bis schwarz in 2368; danach lädt das Spiel die Karte des Spielstands.
EVERMORE_TEST_DATA(load_confirm_yes) {
    MenuCase c;
    if (!load_menu_case(rom_dir, "menu_d", c)) return;
    Compare cmp{c.dump};
    ConfirmRun r;
    // Ab 2368 schreibt schon das Laden (Register, Farben); dort zählt nur das Schwarz.
    if (!run_to_confirm_end(c, cmp, start_keys() + ",2300:b,2350:b", 2400, 2368, r, 2368)) return;
    check(r.confirm->done() && r.confirm->choice() == LoadConfirmScene::Choice::Yes && r.confirm->frame() == 2369 &&
              r.confirm->state().regs.inidisp == 0x8F,
          "Ladefrage: Ja, schwarz, fertig in Bild 2369 (Stand " + std::to_string(r.confirm->frame()) + ")");
    cmp.report("Ladefrage, Ja", "load_confirm_frames_yes");
}

namespace {

// Stand mit einem gültigen Platz 0 auf Karte map (Prüfsumme stimmt), zuletzt benutzt Platz 0.
Sram one_slot(int map) {
    SaveSlot s;
    s.set_boy({'R', 'e', 'x'});
    s.set_dog({'F', 'i', 'd', 'o'});
    s.data[0x111 - 2] = static_cast<std::uint8_t>(map & 0xFF);
    s.data[0x112 - 2] = static_cast<std::uint8_t>(map >> 8);
    Sram sram;
    sram.put_slot(0, s);
    return sram;
}

}  // namespace

// $0104 ist eine Flanke (pad.h, PadLatch): eine gehaltene Richtung wechselt Ja/Nein nur einmal.
EVERMORE_TEST_DATA(load_confirm_held_direction) {
    const auto rom = load_rom_eu(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const NameEntryData base = extract_name_entry(rom);
    const LoadConfirmData data = extract_load_confirm(rom);
    LoadConfirmState st(base, data, one_slot(70), 0, 1000);
    while (!st.looping()) st.step(0);
    for (int i = 0; i < 30; ++i) st.step(static_cast<std::uint16_t>(Pad::Down));
    check(st.on_no(), "Runter 30 Bilder gehalten: einmal auf Nein");
    for (int i = 0; i < 3; ++i) st.step(0);
    st.step(static_cast<std::uint16_t>(Pad::Down));
    st.step(0);
    check(!st.on_no() && st.choice() == LoadConfirmState::Choice::None, "neu gedrückt: zurück auf Ja");
}

// Ein Platz mit gültiger Prüfsumme, aber einer Karte, die es nicht gibt, gilt als leer: B blinkt statt zu fragen.
EVERMORE_TEST_DATA(load_menu_slot_with_unknown_map) {
    const auto rom = load_rom_eu(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const NameEntryData base = extract_name_entry(rom);
    const LoadMenuData data = extract_load_menu(rom);
    const Sram bad = one_slot(500);
    check(bad.slot_valid(0) && !slot_summary(bad, 0).valid && slot_summary(one_slot(70), 0).valid,
          "Karte 500: Platz gilt als leer, Karte 70 als gültig");
    LoadMenuState menu(base, data, bad, 1000);
    while (!menu.loop_started()) menu.step(0);
    menu.step(static_cast<std::uint16_t>(Pad::B));
    check(menu.flash_step() == 1 && menu.choice() == LoadMenuState::Choice::None,
          "B auf dem Platz: Mosaik, keine Wahl");
}

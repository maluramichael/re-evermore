// Abnahme über den ganzen Ablauf: engine/game (Game mit Flow, ohne Fenster, ohne Ton) läuft ab dem Einschalten mit
// genau den Eingaben des Slice-Orakels (docs/slice.md). Anders als die Szenentests startet keine Szene aus einem
// Mesen-Abzug: jede bekommt, was die vorige ihr übergibt, wie im echten Spiel.
//
// Eingaben: Spalte held aus trace.csv im Orakel-Ordner, also genau das, was slice_oracle.lua (Liste STEPS) in jedem
// Bild gehalten hat (Bits wie BTN dort: a, b, x, y, l, r, select, start, up, down, left, right). Bild F des Orakels
// geht an den Ablauf, wenn seine Szene bei Bild F steht (wie tests/test_name_entry.cpp: START in 2153 und 2154). Die
// Tasten laufen über die Tastenbelegung (KeyMap) wie im Fenster.
//
// Je Prüfpunkt, den der Ablauf bei seinem Bild erreicht: das gerenderte Bild pixelgenau gegen screen.png, dazu VRAM,
// CGRAM und OAM gegen die Abzüge (erstes abweichendes Byte). Rot ist jeder Prüfpunkt mit anderem Bild, außer er
// steht hinter dem, was der Ablauf heute gleich erreicht (kE2eReachedUpTo) oder in kE2eOpen. Bei Abweichung liegt das
// eigene Bild als <rom-ordner>/../e2e/<prüfpunkt>.png.
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "game/game.h"
#include "game/game_data.h"
#include "game/menu_stages.h"
#include "gfx/png.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "support.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;
using evermore::test::skip;

namespace {

// Prüfpunkte bis einschließlich dieser Nummer erreicht der Ablauf heute pixelgleich (Logo, Titel, Namenseingabe,
// Vorspann bis "Thirty years later"). Wächst mit jedem Schritt; dahinter wird nur berichtet.
constexpr int kE2eReachedUpTo = 34;
// Prüfpunkte bis kE2eReachedUpTo, die im Ablauf noch nicht gleich sind, mit dem Grund (Name ohne Nummer).
constexpr std::array<std::string_view, 0> kE2eOpen{};

// Mesen-Bits der Spalte held (slice_oracle.lua, BTN) auf Pad-Bits.
constexpr Pad kOracleButtons[] = {Pad::A,     Pad::B,  Pad::X,    Pad::Y,    Pad::L,    Pad::R,
                                  Pad::Select, Pad::Start, Pad::Up, Pad::Down, Pad::Left, Pad::Right};

// Bild -> gehaltene Pad-Bits, nur Bilder mit Tasten. Liest trace.csv zeilenweise (gut 27000 Zeilen).
bool read_inputs(const std::filesystem::path& trace, std::map<int, std::uint16_t>& out) {
    std::ifstream in(trace);
    std::string line;
    if (!std::getline(in, line)) return false;
    std::size_t held_col = 0;
    {
        std::istringstream h(line);
        std::string name;
        for (std::size_t i = 0; std::getline(h, name, ','); ++i)
            if (name == "held") held_col = i;
    }
    if (held_col == 0) return false;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string cell;
        int frame = -1, held = 0;
        for (std::size_t i = 0; i <= held_col && std::getline(s, cell, ','); ++i) {
            if (i == 0) frame = std::stoi(cell);
            if (i == held_col) held = std::stoi(cell);
        }
        if (frame < 0 || held == 0) continue;
        std::uint16_t pad = 0;
        for (std::size_t b = 0; b < std::size(kOracleButtons); ++b)
            if (held & (1 << b)) pad |= static_cast<std::uint16_t>(kOracleButtons[b]);
        out[frame] = pad;
    }
    return true;
}

struct Checkpoint {
    int number = 0;
    int frame = 0;
    std::filesystem::path dir;
    std::string name;  // ohne Nummer
};

int state_frame(const std::filesystem::path& dir) {
    std::vector<std::uint8_t> bytes;
    if (!evermore::test::read_file(dir / "state.json", bytes)) return -1;
    const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    const auto p = text.find("\"frame\":");
    if (p == std::string_view::npos) return -1;
    return std::atoi(std::string(text.substr(p + 8, 12)).c_str());
}

std::vector<Checkpoint> list_checkpoints(const std::filesystem::path& root) {
    std::vector<Checkpoint> out;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        const std::string dir = it->path().filename().string();
        const std::size_t dash = dir.find('-');
        if (!it->is_directory() || dash == std::string::npos || dash == 0) continue;
        Checkpoint c{std::atoi(dir.c_str()), state_frame(it->path()), it->path(), dir.substr(dash + 1)};
        if (c.frame >= 0) out.push_back(std::move(c));
    }
    std::sort(out.begin(), out.end(), [](const Checkpoint& a, const Checkpoint& b) { return a.number < b.number; });
    return out;
}

// Erste Abweichung zweier Bytefolgen: " VRAM 12 Byte anders ab $1234".
template <typename A, typename B>
std::string first_diff(const char* what, const A& got, const B& want, std::size_t count, const char* unit) {
    int bad = 0;
    std::size_t first = count;
    for (std::size_t i = 0; i < count; ++i)
        if (got[i] != want[i]) {
            if (!bad++) first = i;
        }
    if (!bad) return {};
    return std::format(" {} {} {} anders ab ${:04X} ({:04X} statt {:04X})", what, bad, unit, first, got[first],
                       want[first]);
}

struct Result {
    bool reached = false;
    int bad_pixels = -1;
    std::string memory;  // erste Abweichungen in VRAM, CGRAM, OAM
};

Result compare(const PpuState& got, const Checkpoint& c, const std::filesystem::path& out_dir) {
    Result r;
    r.reached = true;
    Image want;
    PpuState mem;
    std::string err;
    if (!load_png((c.dir / "screen.png").wstring(), want, err) || !load_ppu_memory(c.dir.wstring(), mem, err)) {
        r.memory = " Abzug unvollständig: " + err;
        return r;
    }
    const Image img = render(got);
    r.bad_pixels = img.width == want.width && img.height == want.height ? 0 : -1;
    for (std::size_t i = 0; r.bad_pixels >= 0 && i < img.pixels.size(); ++i)
        r.bad_pixels += img.pixels[i] != want.pixels[i] ? 1 : 0;
    r.memory = first_diff("VRAM", got.vram, mem.vram, mem.vram.size(), "Byte") +
               first_diff("CGRAM", got.cgram, mem.cgram, mem.cgram.size(), "Farben") +
               first_diff("OAM", got.oam, mem.oam, mem.oam.size(), "Byte");
    if (r.bad_pixels != 0) {
        std::error_code ec;
        std::filesystem::create_directories(out_dir, ec);
        save_png(img, (out_dir / (c.dir.filename().string() + ".png")).wstring());
    }
    return r;
}

bool open_listed(const std::string& name) {
    return std::find(kE2eOpen.begin(), kE2eOpen.end(), name) != kE2eOpen.end();
}

// Tastenzustand für Game::update aus den Pad-Bits über die Vorgabebelegung (wie gedrückte Tasten im Fenster).
debug::KeyDown keys_for(const KeyMap& map, const std::uint16_t& pad) {
    return [&map, &pad](int vk) {
        for (const Pad p : kOracleButtons)
            if (pressed(pad, p)) {
                const auto& ks = map.keys(p);
                if (std::find(ks.begin(), ks.end(), vk) != ks.end()) return true;
            }
        return false;
    };
}

}  // namespace

EVERMORE_TEST_DATA(e2e_flow_matches_oracle) {
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    std::map<int, std::uint16_t> inputs;
    if (!read_inputs(oracle / "trace.csv", inputs)) return skip("trace.csv fehlt unter " + oracle.string());
    const std::vector<Checkpoint> cps = list_checkpoints(oracle);
    if (cps.empty()) return skip("keine Orakel-Prüfpunkte unter " + oracle.string());
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const GameData data(std::move(rom), Sram{});
    GameSetup setup;
    setup.logic_hz = 50;
    const KeyMap map = KeyMap::defaults();
    Game game(data, std::make_unique<BootStage>(data), setup);
    std::uint16_t pad = 0;
    const debug::KeyDown keys = keys_for(map, pad);
    const auto out_dir = std::filesystem::path(rom_dir).parent_path() / "e2e";

    int exact = 0, reached = 0;
    for (const Checkpoint& c : cps) {
        // Bildgrenze: höchstens so viele Logikbilder, wie das Orakel bis hierher hatte, plus Reserve für stehende
        // Szenen (Ende von BootScene ohne START), damit die Schleife sicher endet.
        for (int guard = 0; guard < c.frame + 100 && game.flow().scene().frame() < c.frame; ++guard) {
            const auto it = inputs.find(game.flow().scene().frame());
            pad = it == inputs.end() ? 0 : it->second;
            game.update(keys, 1);
        }
        const Scene& s = game.flow().scene();
        const std::string label = std::format("{:02}-{} (Bild {})", c.number, c.name, c.frame);
        if (s.frame() != c.frame) {
            std::printf("     %s: nicht erreicht, Ablauf steht in %s bei Bild %d\n", label.c_str(), s.name(), s.frame());
            check(c.number > kE2eReachedUpTo || open_listed(c.name), label + ": erreicht");
            continue;
        }
        ++reached;
        const Result r = compare(s.ppu(), c, out_dir);
        const bool same = r.bad_pixels == 0;
        exact += same;
        const std::string text = label + " in " + s.name() + ": " +
                                 (same ? std::string("gleich") : std::format("{} Pixel anders", r.bad_pixels)) +
                                 (r.memory.empty() ? "" : ";" + r.memory);
        if (c.number > kE2eReachedUpTo || open_listed(c.name)) {
            std::printf("     %s %s\n", same ? "offen, jetzt gleich:" : "offen:", text.c_str());
            continue;
        }
        check(same, text);
    }
    std::printf("     erreicht: %d von %zu Prüfpunkten\n", reached, cps.size());
    evermore::test::progress("e2e_checkpoints_pixel_exact", exact, static_cast<long long>(cps.size()));
}

// DIAG (temporär): Vorspann mit gemischtem Startzustand.
#include "game/flow.h"
#include "game/intro_stage.h"
#include "scene/intro.h"
#include "scene/boot.h"
EVERMORE_TEST_DATA(e2e_diag_intro) {
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    std::map<int, std::uint16_t> inputs;
    if (!read_inputs(oracle / "trace.csv", inputs)) return skip("trace");
    auto rom = evermore::test::load_europe_rom(rom_dir);
    GameData data(std::move(rom), Sram{});
    for (const int m : IntroScene::kMaps) data.load_room(m);
    Flow flow(data, std::make_unique<BootStage>(data));
    PpuState flow_before;
    int intro_first = 0;
    for (int i = 0; i < 4000 && flow.scene().kind() != SceneKind::Intro; ++i) {
        auto prev = flow.scene().clone();
        const auto it = inputs.find(flow.scene().frame());
        const std::uint16_t b = it == inputs.end() ? 0 : it->second;
        flow.step(b);
        if (flow.scene().kind() == SceneKind::Intro) {
            prev->step(b);
            flow_before = prev->ppu();
            intro_first = prev->next_first_frame();
            std::printf("     Übergabe in Bild %d, Vorszene %s Bild %d\n", intro_first, prev->name(), prev->frame());
        }
    }
    const auto dir20 = oracle / "20-name-junge-eingegeben";
    std::vector<std::uint8_t> wram;
    evermore::test::read_file(dir20 / "wram.bin", wram);
    PpuState dump_before;
    bool still = false;
    std::string err;
    load_oracle_checkpoint(dir20.wstring(), dump_before, still, err);
    const auto mem0 = IntroScene::start_memory(false);
    auto lookup = [&data](int m) { return data.room(m); };
    struct Variant {
        const char* name;
        std::span<const std::uint8_t> mem;
        const PpuState* before;
        int load;
    };
    const Variant vs[] = {{"dump wram + dump before", wram, &dump_before, IntroScene::kOracleLoadFrame},
                          {"dump wram + flow before", wram, &flow_before, intro_first + 1},
                          {"start_memory + dump before", mem0, &dump_before, IntroScene::kOracleLoadFrame},
                          {"start_memory + flow before", mem0, &flow_before, intro_first + 1}};
    const std::vector<Checkpoint> cps = list_checkpoints(oracle);
    for (const Variant& v : vs) {
        IntroScene scene(data.rom(), lookup, v.mem, *v.before, v.load);
        std::string line;
        for (const Checkpoint& c : cps) {
            if (c.number < 21 || c.number > 34) continue;
            while (scene.frame() < c.frame && scene.script().error.empty()) scene.step();
            if (scene.frame() != c.frame) break;
            const Result r = compare(scene.ppu(), c, std::filesystem::path(rom_dir).parent_path() / "e2e-diag");
            line += std::format(" {}:{}", c.number, r.bad_pixels);
            if (c.number == 21 || c.number == 29) std::printf("       %d%s\n", c.number, r.memory.c_str());
        }
        std::printf("     %s:%s\n", v.name, line.c_str());
    }
    // Regionen des WRAM: aus start_memory plus eine Region aus dem Abzug, und Abzug ohne eine Region.
    std::vector<std::pair<std::size_t, std::size_t>> regions;
    for (std::size_t a = 0x34D; a < 0x379; a += 2) {
        int n = 0;
        for (std::size_t i = a; i < a + 2; ++i) n += wram[i] != mem0[i];
        if (n) regions.emplace_back(a, a + 2);
    }
    {
        BootScene boot(data.boot(), data.rom());
        std::uint16_t held = 0, pending = 0;
        for (int i = 0; i < 3000 && !boot.title_faded(); ++i) {
            const auto it = inputs.find(boot.frame());
            const std::uint16_t b = it == inputs.end() ? 0 : it->second;
            const std::uint16_t polled = pending;
            pending = static_cast<std::uint16_t>(b & ~held);
            held = b;
            boot.step(polled);
        }
        std::string d, t, z;
        for (std::size_t i = 0x340; i < 0x380; ++i) {
            d += std::format("{:02X}", wram[i]);
            t += std::format("{:02X}", boot.script().mem[i]);
            z += std::format("{:02X}", mem0[i]);
        }
        std::printf("     Abzug 20 $0340: %s\n     Titel-VM $0340: %s (Bild %d)\n     start_mem $0340: %s\n", d.c_str(),
                    t.c_str(), boot.frame(), z.c_str());
        int diff = 0;
        std::size_t first = 0;
        for (std::size_t i = 0; i < 0x20000; ++i)
            if (wram[i] != boot.script().mem[i] && !diff++) first = i;
        std::printf("     Titel-VM gegen Abzug 20: %d Byte anders ab $%05zX\n", diff, first);
    }
    for (int mode = 0; mode < 2; ++mode)
        for (const auto& [a, b] : regions) {
            std::vector<std::uint8_t> m = mode == 0 ? mem0 : wram;
            for (std::size_t i = a; i < b; ++i) m[i] = mode == 0 ? wram[i] : mem0[i];
            IntroScene scene(data.rom(), lookup, m, dump_before, IntroScene::kOracleLoadFrame);
            std::string line;
            for (const Checkpoint& c : cps) {
                if (c.number < 21 || c.number > 34) continue;
                while (scene.frame() < c.frame && scene.script().error.empty()) scene.step();
                if (scene.frame() != c.frame) break;
                const Result r = compare(scene.ppu(), c, std::filesystem::path(rom_dir).parent_path() / "e2e-diag");
                line += std::format(" {}:{}", c.number, r.bad_pixels);
            }
            std::printf("     %s %05zX-%05zX:%s\n", mode == 0 ? "nur" : "ohne", a, b, line.c_str());
        }
    std::printf("     before: %s\n", first_diff("VRAM", flow_before.vram, dump_before.vram, 0x10000, "Byte").c_str());
    std::printf("     before: %s\n", first_diff("CGRAM", flow_before.cgram, dump_before.cgram, 256, "Farben").c_str());
    std::printf("     before: %s\n", first_diff("OAM", flow_before.oam, dump_before.oam, 544, "Byte").c_str());
}


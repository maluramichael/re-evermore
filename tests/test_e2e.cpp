// Abnahme über den ganzen Ablauf: engine/game (Game mit Flow, ohne Fenster, ohne Ton) läuft ab dem Einschalten mit
// genau den Eingaben des Slice-Orakels (docs/slice.md). Anders als die Szenentests startet keine Szene aus einem
// Mesen-Abzug: jede bekommt, was die vorige ihr übergibt, wie im echten Spiel.
//
// Eingaben: Spalte held aus trace.csv im Orakel-Ordner, also genau das, was slice_oracle.lua (Liste STEPS) in jedem
// Bild gehalten hat (Bits wie BTN dort: a, b, x, y, l, r, select, start, up, down, left, right), ein Bild früher
// eingespeist (kTraceInputLead). Die Tasten laufen über die Tastenbelegung (KeyMap) wie im Fenster. Zwischen den
// Prüfpunkten vergleicht der Test INIDISP jedes Bilds mit trace.csv (Takt der Blenden und Szenenwechsel, Bericht).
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
#include "game/scene_carry.h"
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
// Prüfpunkte bis kE2eReachedUpTo, die im Ablauf noch nicht gleich sind (Name ohne Nummer), mit dem Grund. Die
// Übergabe fügt keine Abweichung hinzu.
constexpr std::array<std::string_view, 10> kE2eOpen = {
    // Titel nach dem Blitz (ab Bild 1636, BootScene::kSliceChecked): das Original verliert dort unter CPU-Last Takte
    // und
    // zieht Zufall in der Leerlaufschleife. tests/test_title.cpp ist Takt für Takt gleich, weil es Zufall und Bilder je
    // Takt aus dem Mitschnitt einspeist (BootScene::set_rng_source); der Ablauf hat beides nicht, ohne CPU-Zeitmodell
    // liegen Blitz, Schriftzug (BG-Zeichen ab VRAM $A98A), Logo-Sprites und Copyright Bild für Bild daneben
    // (docs/plan.md, "Verlorene Takte"). Die VRAM-Reste bleiben unsichtbar bis in den Vorspann stehen.
    "titel-blitz-mitte",
    "titel-logo",
    "titel-copyright",
    "titel-copyright-weg",
    "titel-press-start",
    "titel-ausblenden-mitte",
    // Vorspann: Figuren (Junge, Hund, Vögel) fehlen noch im OAM, die BG-Seite ist gleich (scene/intro).
    "vorspann-podunk-einblenden",
    "vorspann-podunk-totale",
    "vorspann-podunk-schwenk",
    "vorspann-villa-schwenk",
};

// Die Spalte held in Zeile F nennt die Tasten, die slice_oracle.lua am Ende von Bild F - 1 gesetzt hat (heldMask()
// vor runSteps); das Spiel liest sie in der Austastlücke direkt danach. Ein Szenenschritt ab Bild F umfasst die
// Austastlücke nach Bild F (BootScene::step), bekommt also Zeile F + 1. Belegt am Takt: mit Zeile F blendet der Titel
// ein Bild später aus als das Orakel (INIDISP 0F statt 0E in Bild 2157) und die Namenseingabe ein Bild später ein.
constexpr int kTraceInputLead = 1;

// Mesen-Bits der Spalte held (slice_oracle.lua, BTN) auf Pad-Bits.
constexpr Pad kOracleButtons[] = {Pad::A,      Pad::B,     Pad::X,  Pad::Y,    Pad::L,    Pad::R,
                                  Pad::Select, Pad::Start, Pad::Up, Pad::Down, Pad::Left, Pad::Right};

// Aus trace.csv (eine Zeile je Bild, gut 27000): gehaltene Tasten und INIDISP am Bildende.
struct Trace {
    std::map<int, std::uint16_t> held;  // Bild -> Pad-Bits, nur Bilder mit Tasten
    std::vector<int> inidisp;           // je Bild, -1 ohne Zeile
};

int column(const std::string& header, std::string_view name) {
    std::istringstream h(header);
    std::string cell;
    for (int i = 0; std::getline(h, cell, ','); ++i)
        if (cell == name) return i;
    return -1;
}

bool read_trace(const std::filesystem::path& path, Trace& out) {
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in, line)) return false;
    const int held_col = column(line, "held"), inidisp_col = column(line, "inidisp");
    if (held_col <= 0 || inidisp_col <= 0) return false;
    const int last_col = std::max(held_col, inidisp_col);
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string cell;
        int frame = -1, held = 0, inidisp = -1;
        for (int i = 0; i <= last_col && std::getline(s, cell, ','); ++i) {
            if (i == 0) frame = std::stoi(cell);
            if (i == held_col) held = std::stoi(cell);
            if (i == inidisp_col) inidisp = std::stoi(cell);
        }
        if (frame < 0) continue;
        if (static_cast<std::size_t>(frame) >= out.inidisp.size()) out.inidisp.resize(frame + 1u, -1);
        out.inidisp[static_cast<std::size_t>(frame)] = inidisp;
        if (held == 0) continue;
        std::uint16_t pad = 0;
        for (std::size_t b = 0; b < std::size(kOracleButtons); ++b)
            if (held & (1 << b)) pad |= static_cast<std::uint16_t>(kOracleButtons[b]);
        out.held[frame] = pad;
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

// Register am Bildanfang, die das Bild bestimmen: Name und Wert der abweichenden (" Register INIDISP 0E statt 0F").
std::string regs_diff(const PpuRegs& g, const PpuRegs& w) {
    std::string out;
    const auto one = [&out](const char* name, int got, int want) {
        if (got != want) out += std::format(" {} {:X} statt {:X}", name, got, want);
    };
    one("INIDISP", g.inidisp, w.inidisp);
    one("OBSEL", g.obsel, w.obsel);
    one("BGMODE", g.bgmode, w.bgmode);
    one("MOSAIC", g.mosaic, w.mosaic);
    one("BG12NBA", g.bg12nba, w.bg12nba);
    one("BG34NBA", g.bg34nba, w.bg34nba);
    for (std::size_t i = 0; i < 4; ++i) {
        one(std::format("BG{}SC", i + 1).c_str(), g.bgsc[i], w.bgsc[i]);
        one(std::format("BG{}HOFS", i + 1).c_str(), g.hofs[i], w.hofs[i]);
        one(std::format("BG{}VOFS", i + 1).c_str(), g.vofs[i], w.vofs[i]);
    }
    one("TM", g.tm, w.tm);
    one("TS", g.ts, w.ts);
    one("CGWSEL", g.cgwsel, w.cgwsel);
    one("CGADSUB", g.cgadsub, w.cgadsub);
    one("COLDATA", g.fixed_color, w.fixed_color);
    one("W12SEL", g.w12sel, w.w12sel);
    one("TMW", g.tmw, w.tmw);
    one("SETINI", g.setini, w.setini);
    return out.empty() ? out : " Register" + out;
}

struct Result {
    bool reached = false;
    int bad_pixels = -1;
    std::string memory;  // erste Abweichungen in Registern, VRAM, CGRAM, OAM
};

Result compare(const PpuState& got, const Checkpoint& c, const std::filesystem::path& out_dir) {
    Result r;
    r.reached = true;
    Image want;
    PpuState mem;
    bool static_frame = false;
    std::string err;
    if (!load_png((c.dir / "screen.png").wstring(), want, err) ||
        !load_oracle_checkpoint(c.dir.wstring(), mem, static_frame, err)) {
        r.memory = " Abzug unvollständig: " + err;
        return r;
    }
    const Image img = render(got);
    r.bad_pixels = img.width == want.width && img.height == want.height ? 0 : -1;
    for (std::size_t i = 0; r.bad_pixels >= 0 && i < img.pixels.size(); ++i)
        r.bad_pixels += img.pixels[i] != want.pixels[i] ? 1 : 0;
    r.memory = regs_diff(got.regs, mem.regs) + first_diff("VRAM", got.vram, mem.vram, mem.vram.size(), "Byte") +
               first_diff("CGRAM", got.cgram, mem.cgram, mem.cgram.size(), "Farben") +
               first_diff("OAM", got.oam, mem.oam, mem.oam.size(), "Byte");
    if (r.bad_pixels != 0) {
        std::error_code ec;
        std::filesystem::create_directories(out_dir, ec);
        save_png(img, (out_dir / (c.dir.filename().string() + ".png")).wstring());
    }
    return r;
}

// Takt zwischen den Prüfpunkten: INIDISP jedes Bilds gegen trace.csv (Helligkeit und Austastung zeigen Blenden und
// Szenenwechsel), je Szene das erste abweichende Bild und die Zahl der Bilder. Nur Bericht.
struct Takt {
    struct Entry {
        int first = -1, got = 0, want = 0, count = 0;
    };
    std::map<std::string, Entry> scenes;
    std::vector<std::string> order;

    void check(const Scene& s, const Trace& t) {
        const int f = s.frame();
        if (f < 0 || static_cast<std::size_t>(f) >= t.inidisp.size() || t.inidisp[static_cast<std::size_t>(f)] < 0)
            return;
        const int want = t.inidisp[static_cast<std::size_t>(f)], got = s.ppu().regs.inidisp;
        if (!scenes.contains(s.name())) order.push_back(s.name());
        Entry& e = scenes[s.name()];
        if (got == want) return;
        if (e.first < 0) e = {f, got, want, 0};
        ++e.count;
    }
    void report() const {
        for (const std::string& n : order) {
            const Entry& e = scenes.at(n);
            if (e.first < 0)
                std::printf("     Takt %s: INIDISP in jedem Bild wie trace.csv\n", n.c_str());
            else
                std::printf("     Takt %s: INIDISP in %d Bildern anders, zuerst Bild %d: %02X statt %02X\n", n.c_str(),
                            e.count, e.first, e.got, e.want);
        }
    }
};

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
    Trace trace;
    if (!read_trace(oracle / "trace.csv", trace)) return skip("trace.csv fehlt unter " + oracle.string());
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
    Takt takt;
    for (const Checkpoint& c : cps) {
        // Bildgrenze: höchstens so viele Logikbilder, wie das Orakel bis hierher hatte, plus Reserve für stehende
        // Szenen (Ende von BootScene ohne START), damit die Schleife sicher endet.
        for (int guard = 0; guard < c.frame + 100 && game.flow().scene().frame() < c.frame; ++guard) {
            const auto it = trace.held.find(game.flow().scene().frame() + kTraceInputLead);
            pad = it == trace.held.end() ? 0 : it->second;
            game.update(keys, 1);
            takt.check(game.flow().scene(), trace);
        }
        const Scene& s = game.flow().scene();
        const std::string label = std::format("{:02}-{} (Bild {})", c.number, c.name, c.frame);
        if (s.frame() != c.frame) {
            std::printf("     %s: nicht erreicht, Ablauf steht in %s bei Bild %d\n", label.c_str(), s.name(),
                        s.frame());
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
    takt.report();
    std::printf("     erreicht: %d von %zu Prüfpunkten\n", reached, cps.size());
    evermore::test::progress("e2e_checkpoints_pixel_exact", exact, static_cast<long long>(cps.size()));
}

// Übergabe ohne Spieldaten (game/scene_carry.h): der Name landet im Puffer des Jungen bzw. Hundes mit 0 dahinter, der
// Rest bleibt; das WRAM-Abbild legt Bank $7F und die Streaming-Puffer an ihre Stellen, ohne den Spielzustand
// anzufassen; ohne Übergabe bleibt es bei keiner.
EVERMORE_TEST(e2e_scene_carry) {
    auto in = std::make_shared<SceneCarry>();
    in->memory.assign(0x20000, 0xAA);
    in->field.bank7f.assign(0x10000, 0x5C);
    in->field.row_buffer[1][3] = 0x1234;
    in->field.col_buffer[0][31] = 0xBEEF;
    const std::vector<std::uint8_t> boy = {'B', 'o', 'y'};
    const auto named = carry_with_name(in, false, boy);
    const auto& m = named->memory;
    check(m[0x2210] == 'B' && m[0x2211] == 'o' && m[0x2212] == 'y' && m[0x2213] == 0 && m[0x2214] == 0xAA &&
              m[0x220F] == 0xAA && m[0x2234] == 0xAA,
          "Name des Jungen ab $2210 mit 0 dahinter, Nachbarn unverändert");
    const std::vector<std::uint8_t> long_name(40, 'x');
    const auto dog = carry_with_name(in, true, long_name);
    check(dog->memory[0x2234] == 'x' && dog->memory[0x2234 + 0x23] == 0 && dog->memory[0x2234 + 0x24] == 0xAA,
          "zu langer Name des Hundes ab $2234 auf den Puffer gekürzt");
    check(in->memory[0x2210] == 0xAA, "die Übergabe davor bleibt unverändert");
    check(carry_with_name(nullptr, false, boy) == nullptr, "ohne Übergabe keine");
    const std::vector<std::uint8_t> w = wram_image(*named);
    check(w.size() == 0x20000 && w[0x2210] == 'B' && w[0x10000] == 0x5C && w[0x1FFFF] == 0x5C,
          "WRAM-Abbild: Spielzustand und Bank $7F");
    check(w[0x09BA + 6] == 0x34 && w[0x09BA + 7] == 0x12 && w[0x08FA + 62] == 0xEF && w[0x08FA + 63] == 0xBE,
          "WRAM-Abbild: Zeilen- und Spaltenpuffer ($09BA, $08FA)");
    check(carry_from_wram(w).row_buffer[1][3] == 0x1234 && carry_from_wram(w).bank7f == in->field.bank7f,
          "carry_from_wram liest zurück, was wram_image schreibt");
}

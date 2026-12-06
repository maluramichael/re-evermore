// Abnahme über den ganzen Ablauf: engine/game (Game mit Flow, ohne Fenster, ohne Ton) läuft ab dem Einschalten mit
// genau den Eingaben des Slice-Orakels (docs/slice.md). Anders als die Szenentests startet keine Szene aus einem
// Mesen-Abzug: jede bekommt, was die vorige ihr übergibt, wie im echten Spiel.
//
// Eingaben: Spalte held aus trace.csv im Orakel-Ordner, also genau das, was slice_oracle.lua (Liste STEPS) in jedem
// Bild gehalten hat (Bits wie BTN dort: a, b, x, y, l, r, select, start, up, down, left, right), ein Bild früher
// eingespeist (Regel in tests/support.h, kTraceInputLead). Die Tasten laufen über die Tastenbelegung (KeyMap) wie im
// Fenster. Zwischen den Prüfpunkten vergleicht der Test INIDISP jedes Bilds mit trace.csv (Bericht).
//
// Takt: Der Ablauf baut keine Ruckler nach (docs/plan.md). Wo das Original bis zu einem Prüfpunkt Takte verloren hat
// (Titel ab dem Blitz, title/oracle/nmi.txt), vergleicht der Test das Bild des Prüfpunkts F mit dem eigenen Bild
// F - verlorene Bilder; nach START zählt der Tastendruck, nicht der Takt.
//
// Je Prüfpunkt, den der Ablauf erreicht: das gerenderte Bild pixelgenau gegen screen.png, dazu Register, VRAM, CGRAM
// und OAM gegen die Abzüge. Pflicht ist alles bis kE2eReachedUpTo außer kE2eOpen, und Karte 70 (kE2eAfterIntro),
// sobald der Vorspann regulär endet. Abweichungen in Bild und Speicher zählen außer in benannten Bereichen
// (kE2eAllowed, kE2eAllowedPixels). Ein offener Prüfpunkt, der gleich geworden ist, ist rot, bis er aus kE2eOpen
// genommen wird. Bei Abweichung liegt das eigene Bild als <rom-ordner>/../e2e/<prüfpunkt>.png.
#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "game/checkpoint.h"
#include "game/game.h"
#include "game/game_data.h"
#include "game/intro_stage.h"
#include "game/menu_stages.h"
#include "game/scene_carry.h"
#include "gfx/png.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "sprite/actor.h"
#include "support.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;
using evermore::test::skip;

namespace {

// Prüfpunkte bis einschließlich dieser Nummer erreicht der Ablauf heute (Logo, Titel, Namenseingabe, Vorspann bis
// "Thirty years later"). Wächst mit jedem Schritt; dahinter wird nur berichtet.
constexpr int kE2eReachedUpTo = 34;

// Prüfpunkte bis kE2eReachedUpTo, deren Bild im Ablauf noch nicht gleich ist, je mit Grund.
struct OpenCheckpoint {
    std::string_view name;  // ohne Nummer
    std::string_view why;
};
constexpr std::array<OpenCheckpoint, 4> kE2eOpen = {{
    {"vorspann-podunk-einblenden", "Junge und Hund vor dem Kino fehlen (Figuren des Vorspanns, scene/intro)"},
    {"vorspann-podunk-totale", "Junge und Hund vor dem Kino fehlen (Figuren des Vorspanns, scene/intro)"},
    {"vorspann-podunk-schwenk", "Junge und Hund fehlen (Figuren des Vorspanns, scene/intro)"},
    {"vorspann-villa-schwenk", "zwei Vögel vor dem Tor fehlen (Figuren des Vorspanns, scene/intro)"},
}};

// Erste spielbare Karte: Pflicht, sobald der Vorspann regulär endet und Karte 70 seine Übergabe bekommt; bis dahin
// steht dort der Rückfall des Ablaufs (Flow::after_intro), und die Prüfpunkte werden nur berichtet.
constexpr std::array<std::string_view, 2> kE2eAfterIntro = {"erste-spielbare-karte", "erste-spielbare-karte-ruhe"};

// Benannte Abweichungen an Pflicht-Prüfpunkten, je mit Grund: Speicherbereiche (Byteadressen bzw. Farbindizes,
// halboffen) und Bildbereiche. Zwei Arten: was der Ablauf ohne Ruckler und ohne den Zufall der Leerlaufschleife nicht
// gleich haben kann (docs/plan.md), und Reste, die nachweislich nicht zu sehen sind (das Bild ist gleich).
struct Allowed {
    enum class Where : std::uint8_t { Vram, Cgram, Oam } where;
    int first_cp, last_cp;  // Prüfpunktnummern
    std::size_t from, to;
    std::string_view why;
};
constexpr std::string_view kWhyBolt =
    "Blitz der Titelszene: Form, Größe und welche Zeichen er aufdeckt zieht das Original aus dem Zufall, den es in der "
    "Leerlaufschleife weiterdreht, so oft die Rechenzeit reicht; mit dem Zufall des Mitschnitts ist die Szene Takt für "
    "Takt gleich (tests/test_title.cpp, set_rng_source)";
constexpr std::string_view kWhyTitlePhase =
    "animierte Zeichen der Titelkarte: nach START zählt der Tastendruck, der Ablauf hat bis dahin aber die Takte mehr "
    "gerechnet, die das Original verloren hat (Ruckler, docs/plan.md), die Animation steht in einer anderen Phase; ab "
    "der Namenseingabe unsichtbare Reste";
constexpr std::string_view kWhyIntroFigures =
    "Figuren des Vorspanns fehlen noch (scene/intro: OAM, Figurenzeichen, OBJ-Farben); an diesen Prüfpunkten ist keine "
    "Figur zu sehen: 21, 22 und 26 mit TM = $04 (nur BG3), 28 bis 34 ohne Figur mit Y unter 224 (state.json vars.oam "
    "= 0)";
constexpr std::array<Allowed, 8> kE2eAllowed = {{
    {Allowed::Where::Vram, 12, 12, 0x0800, 0x0C00, kWhyBolt},  // BG1-Tilemap des Schriftzugs
    {Allowed::Where::Oam, 12, 12, 0x0000, 0x0200, kWhyBolt},   // Blitz-Sprites
    {Allowed::Where::Vram, 12, 22, 0xD000, 0xD800, kWhyBolt},  // Zeichen der Blitz-Sprites, danach Reste
    {Allowed::Where::Oam, 12, 20, 0x0200, 0x0220, kWhyBolt},   // Größenbits der Blitz-Sprites unter dem Bild
    {Allowed::Where::Vram, 17, 34, 0xAC80, 0xB340, kWhyTitlePhase},
    {Allowed::Where::Vram, 21, 34, 0xC000, 0x10000, kWhyIntroFigures},
    {Allowed::Where::Cgram, 21, 34, 0x80, 0x100, kWhyIntroFigures},
    {Allowed::Where::Oam, 21, 34, 0x0000, 0x0220, kWhyIntroFigures},
}};

// Bildbereiche (Pixel, einschließlich), in denen ein Pflicht-Prüfpunkt abweichen darf; außerhalb muss das Bild gleich
// sein.
struct AllowedPixels {
    int cp;
    int x0, y0, x1, y1;
    std::string_view why;
};
constexpr std::array<AllowedPixels, 2> kE2eAllowedPixels = {{
    {12, 88, 40, 208, 160, kWhyBolt},         // Blitz und der Schriftzug, den er gerade aufdeckt
    {17, 32, 152, 223, 167, kWhyTitlePhase},  // animierte Kacheln unten im Bild
}};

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

std::uint16_t pad_bits(int held) {
    std::uint16_t pad = 0;
    for (std::size_t b = 0; b < std::size(kOracleButtons); ++b)
        if (held & (1 << b)) pad |= static_cast<std::uint16_t>(kOracleButtons[b]);
    return pad;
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
        if (held != 0) out.held[frame] = pad_bits(held);
    }
    return true;
}

// Verlorene Bilder des Titels bis Bild F aus title/oracle/nmi.txt (je Bild: Bild, fertig, Takt): F - Takt wächst um
// jeden verlorenen Takt. Bis Prüfpunkt 16 hat der Slice-Lauf dieselben Takte (WRAM $0B19 der Prüfpunkte 11 bis 16 =
// Takt in nmi.txt + 1); nach START zählt der Tastendruck (0).
struct TitleLag {
    evermore::test::PassClock clock;
    int lost(int frame) const { return frame >= evermore::test::kSliceStartStep ? 0 : clock.lost(frame); }
};

TitleLag read_title_lag(const std::filesystem::path& path) {
    return {evermore::test::PassClock::from_nmi(evermore::test::load_nmi(path))};
}

struct Checkpoint {
    int number = 0;
    int frame = 0;
    std::filesystem::path dir;
    std::string name;  // ohne Nummer
};

std::vector<Checkpoint> list_checkpoints(const std::filesystem::path& root) {
    std::vector<Checkpoint> out;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        const std::string dir = it->path().filename().string();
        const std::size_t dash = dir.find('-');
        if (!it->is_directory() || dash == std::string::npos || dash == 0) continue;
        Checkpoint c{std::atoi(dir.c_str()), checkpoint_frame(it->path()), it->path(), dir.substr(dash + 1)};
        if (c.frame >= 0) out.push_back(std::move(c));
    }
    std::sort(out.begin(), out.end(), [](const Checkpoint& a, const Checkpoint& b) { return a.number < b.number; });
    return out;
}

bool allowed(Allowed::Where where, int cp, std::size_t at) {
    return std::any_of(kE2eAllowed.begin(), kE2eAllowed.end(), [&](const Allowed& i) {
        return i.where == where && cp >= i.first_cp && cp <= i.last_cp && at >= i.from && at < i.to;
    });
}

// Abweichungen einer Folge: alle und die außerhalb der benannten Bereiche (" VRAM 12 Byte anders ab $1234 ...").
struct Diff {
    std::string text;
    bool counted = false;  // eine Abweichung außerhalb von kE2eAllowed
};

template <typename A, typename B>
void diff_seq(Diff& d, const char* what, Allowed::Where where, int cp, const A& got, const B& want, std::size_t count) {
    int bad = 0, counted = 0;
    std::size_t first = count;
    std::string spans;  // gezählte Abweichungen als Bereiche, Lücken bis 16 zusammengefasst, höchstens 6
    std::size_t span_from = count, span_to = 0;
    int span_count = 0;
    const auto flush = [&] {
        if (span_from == count) return;
        if (++span_count <= 6) spans += std::format("{}${:04X}-${:04X}", spans.empty() ? "" : ",", span_from, span_to);
        span_from = count;
    };
    for (std::size_t i = 0; i < count; ++i) {
        if (got[i] == want[i]) continue;
        ++bad;
        if (allowed(where, cp, i)) continue;
        if (!counted++) first = i;
        if (span_from != count && i > span_to + 16) flush();
        if (span_from == count) span_from = i;
        span_to = i;
    }
    flush();
    if (!bad) return;
    d.counted = d.counted || counted > 0;
    d.text += std::format(" {} {} anders", what, bad);
    if (counted)
        d.text += std::format(" (gezählt {} in {}{}: ab ${:04X} {:04X} statt {:04X})", counted, spans,
                              span_count > 6 ? ",..." : "", first, static_cast<unsigned>(got[first]),
                              static_cast<unsigned>(want[first]));
}

// Register am Bildanfang, die das Bild bestimmen (" Register INIDISP 0E statt 0F").
void diff_regs(Diff& d, const PpuRegs& g, const PpuRegs& w) {
    std::string out;
    const auto one = [&out](std::string_view name, int got, int want) {
        if (got != want) out += std::format(" {} {:X} statt {:X}", name, got, want);
    };
    one("INIDISP", g.inidisp, w.inidisp);
    one("OBSEL", g.obsel, w.obsel);
    one("BGMODE", g.bgmode, w.bgmode);
    one("MOSAIC", g.mosaic, w.mosaic);
    one("BG12NBA", g.bg12nba, w.bg12nba);
    one("BG34NBA", g.bg34nba, w.bg34nba);
    for (std::size_t i = 0; i < 4; ++i) {
        one(std::format("BG{}SC", i + 1), g.bgsc[i], w.bgsc[i]);
        one(std::format("BG{}HOFS", i + 1), g.hofs[i], w.hofs[i]);
        one(std::format("BG{}VOFS", i + 1), g.vofs[i], w.vofs[i]);
    }
    one("TM", g.tm, w.tm);
    one("TS", g.ts, w.ts);
    one("CGWSEL", g.cgwsel, w.cgwsel);
    one("CGADSUB", g.cgadsub, w.cgadsub);
    one("COLDATA", g.fixed_color, w.fixed_color);
    one("W12SEL", g.w12sel, w.w12sel);
    one("TMW", g.tmw, w.tmw);
    one("SETINI", g.setini, w.setini);
    if (out.empty()) return;
    d.text += " Register" + out;
    d.counted = true;
}

struct Result {
    int bad_pixels = -1;                   // alle abweichenden Pixel
    int counted_pixels = -1;               // davon außerhalb von kE2eAllowedPixels
    int x0 = 0, y0 = 0, x1 = -1, y1 = -1;  // Rechteck um die abweichenden Pixel
    Diff memory;
};

bool allowed_pixel(int cp, int x, int y) {
    return std::any_of(kE2eAllowedPixels.begin(), kE2eAllowedPixels.end(), [&](const AllowedPixels& a) {
        return a.cp == cp && x >= a.x0 && x <= a.x1 && y >= a.y0 && y <= a.y1;
    });
}

void count_pixels(Result& r, int cp, const Image& got, const Image& want) {
    if (got.width != want.width || got.height != want.height) return;
    r.bad_pixels = r.counted_pixels = 0;
    for (int y = 0; y < got.height; ++y)
        for (int x = 0; x < got.width; ++x) {
            if (got.at(x, y) == want.at(x, y)) continue;
            if (!r.bad_pixels++) r.x0 = r.x1 = x, r.y0 = r.y1 = y;
            r.x0 = std::min(r.x0, x), r.x1 = std::max(r.x1, x), r.y1 = y;
            r.counted_pixels += allowed_pixel(cp, x, y) ? 0 : 1;
        }
}

Result compare(const PpuState& got, const Checkpoint& c, const std::filesystem::path& out_dir) {
    Result r;
    Image want;
    PpuState dump;
    bool static_frame = false;
    std::string err;
    if (!load_png((c.dir / "screen.png").wstring(), want, err) ||
        !load_oracle_checkpoint(c.dir.wstring(), dump, static_frame, err)) {
        r.memory = {" Abzug unvollständig: " + err, true};
        return r;
    }
    const Image img = render(got);
    count_pixels(r, c.number, img, want);
    diff_regs(r.memory, got.regs, dump.regs);
    diff_seq(r.memory, "VRAM", Allowed::Where::Vram, c.number, got.vram, dump.vram, dump.vram.size());
    diff_seq(r.memory, "CGRAM", Allowed::Where::Cgram, c.number, got.cgram, dump.cgram, dump.cgram.size());
    diff_seq(r.memory, "OAM", Allowed::Where::Oam, c.number, got.oam, dump.oam, dump.oam.size());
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

const OpenCheckpoint* open_entry(const std::string& name) {
    const auto it =
        std::find_if(kE2eOpen.begin(), kE2eOpen.end(), [&](const OpenCheckpoint& o) { return o.name == name; });
    return it == kE2eOpen.end() ? nullptr : &*it;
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

// Der Ablauf mit den Eingaben des Orakels, Bild für Bild bis zu einem Ziel.
class E2eRun {
public:
    E2eRun(const GameData& data, const Trace& trace)
        : trace_(trace), game_(data, std::make_unique<BootStage>(data), setup()), keys_(keys_for(map_, pad_)) {}

    // Bis die Szene bei Bild target steht; Bildgrenze gegen stehende Szenen (Ende von BootScene ohne START).
    void run_to(int target) {
        for (int guard = 0; guard < target + 100 && game_.flow().scene().frame() < target; ++guard) step();
    }
    // Im Vorspann Takt für Takt (die Engine verliert dort keine Takte, docs/plan.md): bis der Takt, der im Mitschnitt
    // at.tick ist (gezählt ab dessen erstem Durchlauf first_tick), begonnen hat, und at.frames_after Bilder danach,
    // höchstens bis der nächste Durchlauf beginnt (dessen NMI zeigt den Stand nach at.tick). false, wenn der Ablauf den
    // Vorspann vorher verlässt oder bis Bild limit nicht hinkommt.
    bool run_to_intro(const evermore::test::PassClock::At& at, std::uint32_t first_tick, int limit) {
        const std::uint32_t want = at.tick - first_tick;
        while (scene().frame() < limit) {
            const Scene& s = scene();
            if (s.kind() == SceneKind::Intro) {
                const IntroScene& intro = static_cast<const IntroStage&>(s).scene();
                intro_seen_ = true;
                // Takte ab dem ersten Durchlauf des Vorspanns; vor ihm (Lader) ist tick - first_pass_tick negativ.
                const auto rel = static_cast<std::int64_t>(intro.script().r32(script::kTick)) -
                                 static_cast<std::int64_t>(intro.first_pass_tick());
                if (rel > static_cast<std::int64_t>(want)) return true;
                if (rel == static_cast<std::int64_t>(want)) {
                    if (begun_tick_ != want) begun_frame_ = s.frame();
                    begun_tick_ = want;
                    if (s.frame() >= begun_frame_ + at.frames_after) return true;
                }
            } else if (intro_seen_) {
                return false;  // Vorspann verlassen
            }
            step();
        }
        return false;
    }
    const Scene& scene() const { return game_.flow().scene(); }
    // Der Vorspann ist regulär zu Ende gegangen (IntroScene::done), nicht am Ende seines Nachbaus.
    bool intro_done() const { return intro_done_; }
    void report() const { takt_.report(); }

private:
    void step() {
        const Scene& s = game_.flow().scene();
        if (s.kind() == SceneKind::Intro) intro_done_ = static_cast<const IntroStage&>(s).scene().done();
        const auto it = trace_.held.find(s.frame() + evermore::test::kTraceInputLead);
        pad_ = it == trace_.held.end() ? 0 : it->second;
        game_.update(keys_, 1);
        takt_.check(game_.flow().scene(), trace_);
    }
    static GameSetup setup() {
        GameSetup s;
        s.logic_hz = 50;
        return s;
    }
    const Trace& trace_;
    const KeyMap map_ = KeyMap::defaults();
    std::uint16_t pad_ = 0;
    Game game_;
    debug::KeyDown keys_;
    Takt takt_;
    bool intro_done_ = false;
    bool intro_seen_ = false;
    std::uint32_t begun_tick_ = ~0u;
    int begun_frame_ = 0;
};

// Was ein Prüfpunkt bedeutet: Pflicht (rot bei jeder Abweichung) oder nur Bericht.
bool required(const Checkpoint& c, const E2eRun& run) {
    if (std::find(kE2eAfterIntro.begin(), kE2eAfterIntro.end(), c.name) != kE2eAfterIntro.end())
        return run.intro_done();
    return c.number <= kE2eReachedUpTo && !open_entry(c.name);
}

void judge(const Checkpoint& c, const E2eRun& run, int target, const Result& r, const std::string& scene_name) {
    const bool same = r.bad_pixels == 0;
    const std::string label =
        std::format("{:02}-{} (Bild {}{})", c.number, c.name, c.frame,
                    target == c.frame ? std::string() : std::format(", im Takt eigenes Bild {}", target));
    const std::string pixels =
        same ? std::string("gleich")
             : std::format(
                   "{} Pixel anders in x {}-{}, y {}-{}{}", r.bad_pixels, r.x0, r.x1, r.y0, r.y1,
                   r.counted_pixels == r.bad_pixels ? std::string() : std::format(" (gezählt {})", r.counted_pixels));
    const std::string text =
        label + " in " + scene_name + ": " + pixels + (r.memory.text.empty() ? "" : ";" + r.memory.text);
    if (const OpenCheckpoint* o = c.number <= kE2eReachedUpTo ? open_entry(c.name) : nullptr) {
        check(!same, text + (same ? " (jetzt gleich: aus kE2eOpen nehmen)" : std::format(" (offen: {})", o->why)));
        return;
    }
    if (!required(c, run)) {
        std::printf("     offen: %s\n", text.c_str());
        return;
    }
    check(r.counted_pixels == 0 && !r.memory.counted, text);
}

}  // namespace

EVERMORE_TEST_DATA(e2e_flow_matches_oracle) {
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    Trace trace;
    if (!read_trace(oracle / "trace.csv", trace)) return skip("trace.csv fehlt unter " + oracle.string());
    const std::vector<Checkpoint> cps = list_checkpoints(oracle);
    if (cps.empty()) return skip("keine Orakel-Prüfpunkte unter " + oracle.string());
    // Vorspann: Takt für Takt über den Durchlauf-Mitschnitt (wie tests/test_intro.cpp); ohne ihn nach Bildern.
    const auto intro_clock = evermore::test::PassClock::from_passes(
        evermore::test::dump_dir(rom_dir, "EVERMORE_INTRO_TRACE", std::filesystem::path("intro") / "trace1") /
        "passes.txt");
    const TitleLag lag = read_title_lag(std::filesystem::path(rom_dir).parent_path() / "title" / "oracle" / "nmi.txt");
    if (lag.clock.empty()) return skip("title/oracle/nmi.txt fehlt (verlorene Takte des Titels)");
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("keine Europa-ROM unter " + rom_dir);
    const GameData data(std::move(rom), Sram{});
    E2eRun run(data, trace);
    const auto out_dir = std::filesystem::path(rom_dir).parent_path() / "e2e";
    int exact = 0, reached = 0;
    for (const Checkpoint& c : cps) {
        int target = c.frame - lag.lost(c.frame);
        evermore::test::PassClock::At at;
        bool reached_here = true;
        if (!intro_clock.empty() && c.frame <= intro_clock.last_frame() && intro_clock.at(c.frame, at)) {
            reached_here = run.run_to_intro(at, intro_clock.first_tick(), target);
            target = run.scene().frame();
        } else {
            run.run_to(target);
        }
        const Scene& s = run.scene();
        if (!reached_here || s.frame() != target) {
            std::printf("     %02d-%s: nicht erreicht, Ablauf steht in %s bei Bild %d\n", c.number, c.name.c_str(),
                        s.name(), s.frame());
            check(!required(c, run), c.name + ": erreicht");
            continue;
        }
        ++reached;
        const Result r = compare(s.ppu(), c, out_dir);
        exact += r.bad_pixels == 0;
        judge(c, run, target, r, s.name());
    }
    run.report();
    std::printf("     erreicht: %d von %zu Prüfpunkten\n", reached, cps.size());
    evermore::test::progress("e2e_checkpoints_pixel_exact", exact, static_cast<long long>(cps.size()));
}

// Übergabe ohne Spieldaten (game/scene_carry.h): der Name landet im Puffer des Jungen bzw. Hundes mit 0 dahinter, der
// Rest bleibt; ohne Übergabe bleibt es bei keiner. Bank $7F und Streaming-Puffer gehen getrennt weiter und lassen sich
// verlustfrei in ein WRAM-Abbild schreiben und zurücklesen (FieldStage::after_script).
EVERMORE_TEST(e2e_scene_carry) {
    auto in = std::make_shared<SceneCarry>();
    in->memory.assign(0x20000, 0xAA);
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
    FieldCarry field;
    field.bank7f.assign(0x10000, 0x5C);
    field.row_buffer[1][3] = 0x1234;
    field.col_buffer[0][31] = 0xBEEF;
    std::vector<std::uint8_t> w(0x20000, 0xAA);
    carry_to_wram(field, w);
    check(w[0x10000] == 0x5C && w[0x1FFFF] == 0x5C && w[0x09BA + 6] == 0x34 && w[0x09BA + 7] == 0x12 &&
              w[0x08FA + 62] == 0xEF && w[0x08FA + 63] == 0xBE && w[0x2210] == 0xAA,
          "Bank $7F, Zeilen- und Spaltenpuffer ($09BA, $08FA) an ihren Stellen, sonst nichts");
    const FieldCarry back = carry_from_wram(w);
    check(back.bank7f == field.bank7f && back.row_buffer == field.row_buffer && back.col_buffer == field.col_buffer,
          "carry_from_wram liest zurück, was carry_to_wram schreibt");
}

// Übergabe im Spieltakt wirft nicht (sprite/actor.h): eine Figurenkette im Kreis oder außerhalb des WRAM erkennt
// actor_chain_valid, bevor die Kartenszene den Stand wie einen Abzug liest.
EVERMORE_TEST(e2e_actor_chain_valid) {
    std::vector<std::uint8_t> w(0x20000, 0);
    check(actor_chain_valid(w), "leere Kette");
    const auto put = [&w](std::size_t at, std::uint16_t v) {
        w[at] = static_cast<std::uint8_t>(v);
        w[at + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    constexpr std::size_t kHead = 0x3DDF, kNext = 0x5E;
    put(kHead, 0x4E89);
    put(0x4E89 + kNext, 0x4F37);
    check(actor_chain_valid(w), "Junge und Hund");
    put(0x4F37 + kNext, 0x4E89);
    check(!actor_chain_valid(w), "Kette im Kreis");
    put(0x4F37 + kNext, 0xFFF0);
    put(0xFFF0 + kNext, 0);
    check(actor_chain_valid(w), "Figur am Ende von Bank $7E liegt noch im WRAM");
    check(!actor_chain_valid(std::vector<std::uint8_t>(0x100, 0)), "zu kurzer Speicher");
}

// Abnahme über den ganzen Ablauf: engine/game (Game mit Flow, ohne Fenster, ohne Ton) läuft ab dem Einschalten mit
// genau den Eingaben des Slice-Orakels (docs/slice.md). Anders als die Szenentests startet keine Szene aus einem
// Mesen-Abzug: jede bekommt, was die vorige ihr übergibt, wie im echten Spiel.
//
// Eingaben: Spalte held aus trace.csv im Orakel-Ordner, also genau das, was slice_oracle.lua (Liste STEPS) in jedem
// Bild gehalten hat (Bits wie BTN dort: a, b, x, y, l, r, select, start, up, down, left, right), ein Bild früher
// eingespeist (Regel in tests/support.h, kTraceInputLead). Die Tasten laufen über die Tastenbelegung (KeyMap) wie im
// Fenster. Zwischen den Prüfpunkten vergleicht der Test INIDISP jedes Bilds mit trace.csv (Bericht).
//
// Ringmenü: solange es offen ist, steht $0B19; die Tasten laufen dann je Videobild ab dem letzten Durchlauf weiter.
//
// Takt: Der Ablauf baut keine Ruckler nach (docs/plan.md). Wo das Original bis zu einem Prüfpunkt Takte verloren hat
// (Titel ab dem Blitz, title/oracle/nmi.txt), vergleicht der Test das Bild des Prüfpunkts F mit dem eigenen Bild
// F - verlorene Bilder; nach START zählt der Tastendruck, nicht der Takt.
//
// Je Prüfpunkt, den der Ablauf erreicht: das gerenderte Bild pixelgenau gegen screen.png, dazu Register, VRAM, CGRAM
// und OAM gegen die Abzüge. Pflicht ist alles bis kE2eReachedUpTo und Karte 70 bis kE2eFieldUpTo, sobald sie die
// Übergabe des regulär beendeten Vorspanns bekommt. Abweichungen in Bild und Speicher zählen außer in benannten
// Bereichen (kE2eAllowed, kE2eAllowedPixels). Pflicht-Prüfpunkte, die noch nicht gleich sind, stehen mit Grund in
// kE2eOpen; ein offener, der den Vergleich besteht, ist rot, bis er aus kE2eOpen genommen wird. Bei Abweichung liegt
// das eigene Bild als <rom-ordner>/../e2e/<prüfpunkt>.png, mit EVERMORE_E2E_DUMP=1 Bild, VRAM, CGRAM und OAM jedes
// erreichten Prüfpunkts (.vram, .cgram, .oam) und der Spielzustand der Szene (.wram, scene_memory).
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "e2e_trace.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game/game_data.h"
#include "game/intro_stage.h"
#include "game/menu_stages.h"
#include "game/scene_carry.h"
#include "gfx/png.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "script/memory.h"
#include "sprite/actor.h"
#include "support.h"
#include "world/movement.h"

using namespace evermore;
using namespace evermore::game;
using evermore::test::check;
using evermore::test::Checkpoint;
using evermore::test::checkpoint_tick;
using evermore::test::kOracleButtons;
using evermore::test::list_checkpoints;
using evermore::test::read_trace;
using evermore::test::skip;
using evermore::test::Trace;

namespace {

// Prüfpunkte bis einschließlich dieser Nummer erreicht der Ablauf heute: Logo, Titel, Namenseingabe und der ganze
// Vorspann bis "Now what?" (72, das Skript von Karte 70 endet). Wächst mit jedem Schritt; dahinter wird nur berichtet.
constexpr int kE2eReachedUpTo = 72;

// Erste spielbare Karte nach dem Vorspann bis einschließlich dieser Nummer (74: der Junge beim Behälter, 75-78: dessen
// Skript bis zum Beginn des Kampfs): Pflicht, sobald Karte 70 die Übergabe des regulär beendeten Vorspanns bekommt
// (FieldStage::handed_over); steht dort der Rückfall des Ablaufs (Flow::after_intro), nur Bericht. 79 ist der
// Statusring. Offen (nur Bericht): 80, 82-84, 88, 90 sind Seiten und 86 die Zielwahl (beide fehlen). In 81, 85, 87,
// 89, 91, 92 weichen im Bild nur die Roboter ab (Gegnerlogik fehlt), im VRAM dazu die Reste, die der Rückweg einer
// Seite aufs Feld ($9092CC, $8CAED7) anders hinterlässt.
constexpr int kE2eFieldUpTo = 79;
// Ohne den Mitschnitt der Durchläufe (field/trace-map70) laufen Tasten nach Bildnummer: Pflicht nur bis vor dem Skript.
constexpr int kE2eFieldUpToWithoutClock = 74;

// Karte 70 Takt für Takt: Figur (boy_x, boy_y) und Kamera nach jedem Durchlauf gegen trace.csv, Pflicht bis zu diesem
// Bild des Orakels (Prüfpunkt 78; ab 20157 das Ringmenü). Darin der Lauf des Jungen über die gesuchte Spur ($6C).
constexpr int kE2eFieldTaktUntil = 20155;
// Der Knopfauslöser des Behälters (B bei (518, 217), Skript $0AA4 aus der Knopfliste, movement.md) wird im selben Bild
// erkannt, in dem das Original sein Skript startet (Mitschnitt ops.txt: Bild 19276 mit $9CC913, das Skript läuft ab
// dem nächsten Durchlauf).
constexpr int kE2eContainerFrame = 19275;
constexpr std::uint16_t kE2eContainerScript = 0x0AA4;
// Durchlauf, in dem Y das Ringmenü anfordert (Prüfnaht für die Roboter in E2eRun::setup).
constexpr int kE2eRingRequestFrame = 20157;

// An diesen Prüfpunkten muss das Bild gleich sein, auch solange sie wegen VRAM, CGRAM oder OAM in kE2eOpen stehen:
// die Übergabe an die Kartenszene samt Textanzeige (72: "Now what?" noch im Bild, 73: nach dem ersten NMI der
// Kartenszene zu), die Karte bis zum Beginn des Kampfs (74-78) und der Statusring (79).
constexpr int kE2ePixelsFrom = 72, kE2ePixelsTo = 79;

// Pflicht-Prüfpunkte, die im Ablauf noch nicht gleich sind, je Bereich (Nummern, einschließlich) mit dem, was abweicht,
// und der Ursache, soweit bekannt.
struct OpenCheckpoints {
    int first, last;
    std::string_view why;
};
constexpr std::array<OpenCheckpoints, 0> kE2eOpen = {};

// Benannte Abweichungen an Pflicht-Prüfpunkten, je mit Grund: Speicherbereiche (Byteadressen bzw. Farbindizes,
// halboffen) und Bildbereiche. Zwei Arten: was der Ablauf ohne Ruckler und ohne den Zufall der Leerlaufschleife nicht
// gleich haben kann (docs/plan.md), und Reste, die nachweislich nicht zu sehen sind (das Bild ist gleich).
struct Allowed {
    enum class Where : std::uint8_t { Vram, Cgram, Oam } where;
    int first_cp, last_cp;  // Prüfpunktnummern
    std::size_t from, to;
    std::string_view why;
};
constexpr std::size_t kWramFigurePhase = 0x0F38;  // Bildtakt der Figurenschleife ($8FAF7B)
// Figur des Jungen ($4EA3, $4EA5 = Block $4E89 + $1A, + $1C; Spalten boy_x, boy_y in trace.csv) und Kamera ($59, $5B).
constexpr std::size_t kWramBoyX = 0x4EA3, kWramBoyY = 0x4EA5, kWramCamX = 0x0059, kWramCamY = 0x005B;

constexpr std::string_view kWhyBolt =
    "Blitz der Titelszene: Form, Größe und welche Zeichen er aufdeckt zieht das Original aus dem Zufall, den es in der "
    "Leerlaufschleife weiterdreht, so oft die Rechenzeit reicht; mit dem Zufall des Mitschnitts ist die Szene Takt für "
    "Takt gleich (tests/test_title.cpp, set_rng_source)";
constexpr std::string_view kWhyTitlePhase =
    "animierte Zeichen der Titelkarte: nach START zählt der Tastendruck, der Ablauf hat bis dahin aber die Takte mehr "
    "gerechnet, die das Original verloren hat (Ruckler, docs/plan.md), die Animation steht in einer anderen Phase; ab "
    "der Namenseingabe unsichtbare Reste";
constexpr std::string_view kWhyTitleRemnant =
    "Zeichen der Titelkarte in der Phase von kWhyTitlePhase, die der Vorspann nie überschreibt: an jedem Prüfpunkt ab "
    "21 dieselben 72 Byte wie an Prüfpunkt 20, im Original wie im Ablauf (EVERMORE_E2E_DUMP); das Bild ist gleich";
constexpr std::string_view kWhyIntroBolt =
    "Blitze auf Karte 70 (ab Bild 13552): ihre Form zieht das Original aus dem Zufall der Leerlaufschleife; davon "
    "hängen die Plätze der Sprite-Zeichen, die Reste in unbenutzten Plätzen und die hohen OAM-Bits hinter dem letzten "
    "Eintrag ab, dazu über das Beben die Zeile 3 der Tilemaps BG1/BG2 (Spaltenpuffer $0900/$0940, außerhalb des "
    "Bildes). Mit dem Zufall des Originals ist alles gleich (tests/test_intro.cpp, set_bolt_rng)";
constexpr std::array<Allowed, 19> kE2eAllowed = {{
    {Allowed::Where::Vram, 12, 12, 0x0800, 0x0C00, kWhyBolt},  // BG1-Tilemap des Schriftzugs
    {Allowed::Where::Oam, 12, 12, 0x0000, 0x0200, kWhyBolt},   // Blitz-Sprites
    // Zeichen der Blitz-Sprites, danach Reste in unbenutzten Plätzen, bis die Figuren des Vorspanns sie neu belegen
    // (an 23 und 24 noch $D140-$D67F, ab 25 gleich)
    {Allowed::Where::Vram, 12, 24, 0xD000, 0xD800, kWhyBolt},
    {Allowed::Where::Oam, 12, 20, 0x0200, 0x0220, kWhyBolt},  // Größenbits der Blitz-Sprites unter dem Bild
    {Allowed::Where::Vram, 17, 20, 0xAC8A, 0xB33D, kWhyTitlePhase},
    {Allowed::Where::Vram, 21, 79, 0xB0A2, 0xB33D, kWhyTitleRemnant},
    {Allowed::Where::Vram, 55, 74, 0xE100, 0xE6F0, kWhyIntroBolt},  // 16x16-Plätze der Blitzglieder
    {Allowed::Where::Vram, 75, 79, 0xE100, 0xE740, kWhyIntroBolt},  // dazu die untere Hälfte des letzten Platzes
    {Allowed::Where::Vram, 68, 79, 0xF180, 0xF400, kWhyIntroBolt},  // ab 68 in anderer Folge belegte Plätze
    {Allowed::Where::Oam, 55, 55, 0x0000, 0x0034, kWhyIntroBolt},   // Blitz-Sprites
    {Allowed::Where::Oam, 55, 55, 0x0200, 0x0203, kWhyIntroBolt},   // ihre Größenbits
    {Allowed::Where::Oam, 56, 58, 0x0202, 0x0204, kWhyIntroBolt},   // Bits hinter dem letzten Eintrag
    {Allowed::Where::Oam, 56, 64, 0x0206, 0x0207, kWhyIntroBolt},
    {Allowed::Where::Oam, 56, 78, 0x0207, 0x0209, kWhyIntroBolt},
    {Allowed::Where::Oam, 79, 79, 0x002A, 0x002B, kWhyIntroBolt},   // HUD-Figur hinter Cursor und Symbolen
    {Allowed::Where::Oam, 68, 68, 0x003E, 0x003F, kWhyIntroBolt},   // Kachelnummer eines Eintrags: anderer Platz
    {Allowed::Where::Oam, 70, 78, 0x0002, 0x0003, kWhyIntroBolt},   // Kachelnummer der HUD-Figur: anderer Platz
    {Allowed::Where::Vram, 59, 67, 0x00C0, 0x0100, kWhyIntroBolt},  // Zeile 3 der BG1-Tilemap
    {Allowed::Where::Vram, 59, 67, 0x08C0, 0x0900, kWhyIntroBolt},  // und der BG2-Tilemap
}};

// Bildbereiche (Pixel, einschließlich), in denen ein Pflicht-Prüfpunkt abweichen darf; außerhalb muss das Bild gleich
// sein.
struct AllowedPixels {
    int cp;
    int x0, y0, x1, y1;
    std::string_view why;
};
constexpr std::array<AllowedPixels, 3> kE2eAllowedPixels = {{
    {12, 88, 40, 208, 160, kWhyBolt},         // Blitz und der Schriftzug, den er gerade aufdeckt
    {17, 32, 152, 223, 167, kWhyTitlePhase},  // animierte Kacheln unten im Bild
    {55, 109, 49, 145, 71, kWhyIntroBolt},    // die Blitze selbst
}};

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

// EVERMORE_E2E_DUMP=1: Speicher jedes erreichten Prüfpunkts ablegen (Untersuchung von Abweichungen).
bool dump_memory() {
    char v[4] = {};
    return GetEnvironmentVariableA("EVERMORE_E2E_DUMP", v, sizeof(v)) > 0 && v[0] == '1';
}

void write_bytes(const std::filesystem::path& path, std::span<const std::byte> bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

// Spielzustand der Szene als WRAM-Abbild, soweit sie einen führt (Vorspann: Speicher der VM, Karte mit Spielerfigur).
std::span<const std::uint8_t> scene_memory(const Scene& s) {
    if (s.kind() == SceneKind::Intro) return static_cast<const IntroStage&>(s).scene().script().mem;
    if (s.kind() == SceneKind::Field) return static_cast<const FieldStage&>(s).wram();
    return {};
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
    const std::filesystem::path base = out_dir / c.dir.filename();
    std::error_code ec;
    if (r.bad_pixels != 0 || dump_memory()) std::filesystem::create_directories(out_dir, ec);
    if (r.bad_pixels != 0 || dump_memory()) save_png(img, std::filesystem::path(base).concat(".png").wstring());
    if (dump_memory()) {
        write_bytes(std::filesystem::path(base).concat(".vram"), std::as_bytes(std::span(got.vram)));
        write_bytes(std::filesystem::path(base).concat(".cgram"), std::as_bytes(std::span(got.cgram)));
        write_bytes(std::filesystem::path(base).concat(".oam"), std::as_bytes(std::span(got.oam)));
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
        const Trace::Row* row = t.row(f);
        if (!row) return;
        const int want = row->inidisp, got = s.ppu().regs.inidisp;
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

const OpenCheckpoints* open_entry(int number) {
    const auto it = std::find_if(kE2eOpen.begin(), kE2eOpen.end(),
                                 [number](const OpenCheckpoints& o) { return number >= o.first && number <= o.last; });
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
    E2eRun(const GameData& data, const Trace& trace, IntroSeam seam, Bytes ring_wram)
        : trace_(trace),
          ring_wram_(ring_wram),
          game_(data, std::make_unique<BootStage>(data), setup(std::move(seam))),
          keys_(keys_for(map_, pad_)) {}

    // Bis die Szene bei Bild target steht; Bildgrenze gegen stehende Szenen (Ende von BootScene ohne START).
    void run_to(int target) {
        for (int guard = 0; guard < target + 100 && game_.flow().scene().frame() < target; ++guard) step();
    }
    // Im Vorspann Takt für Takt (die Engine verliert dort keine Takte, docs/plan.md): bis der Takt, der im Mitschnitt
    // at.tick ist (gezählt ab dessen erstem Durchlauf first_tick), begonnen hat, und at.frames_after Bilder danach,
    // höchstens bis der nächste Durchlauf beginnt (dessen NMI zeigt den Stand nach at.tick). Endet der Vorspann nach
    // at.tick, bevor at.frames_after Bilder um sind (sein letzter Takt), zählen die Bilder in der Karte weiter. false,
    // wenn der Ablauf den Vorspann vor at.tick verlässt oder bis Bild limit nicht hinkommt.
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
                if (begun_tick_ != want) return false;  // Vorspann vor dem Takt verlassen
                if (s.frame() >= begun_frame_ + at.frames_after) return true;
            }
            step();
        }
        return false;
    }
    const Scene& scene() const { return game_.flow().scene(); }
    // Karte 70 hat die Übergabe des regulär beendeten Vorspanns bekommen (FieldStage::handed_over), nicht den
    // Rückfall des Ablaufs.
    bool intro_handed_over() const { return intro_end_ == IntroEnd::HandedOver; }
    // Übergabe der Namenseingabe an den Vorspann (Spielzustand), nullptr, solange es keine gab.
    const SceneCarry* name_carry() const { return name_carry_.get(); }
    void report() const;
    // Nach dem Vorspann: das Original ist um die Takte, die es dort verloren hat, später dran. Die Uhr richtet sich am
    // letzten Prüfpunkt des Vorspanns aus (oracle_frame = Bild des Orakels, das die Szene jetzt zeigt, base_tick = sein
    // Zähler $0B19); danach läuft die Karte Takt für Takt: Schritt n der Engine ist der Durchlauf base_tick + n des
    // Originals, und ein Prüfpunkt oder eine Taste im Bild F des Orakels gehört zu dem Durchlauf, der bis F begonnen
    // hat (clock, Mitschnitt der Durchläufe ab dem Spielstand von Prüfpunkt 72, tools/field/intro_trace.py).
    void align_to(int oracle_frame, const evermore::test::PassClock* clock, std::uint32_t base_tick) {
        oracle_ahead_ = oracle_frame - scene().frame();
        // Ohne Mitschnitt (oder ohne Zähler des Prüfpunkts) bleibt es beim Versatz in Bildern.
        field_clock_ = clock && !clock->empty() && base_tick != 0 ? clock : nullptr;
        field_base_tick_ = base_tick;
        field_base_frame_ = scene().frame();
        field_own_tick_ = peek_u32(scene_memory(scene()), script::kTick);
        begun_tick_ = ~0u;
    }
    bool has_field_clock() const { return field_clock_ != nullptr; }
    // Hat die Uhr der Karte das Bild? Dann zählt run_to_field Takte: Skripte warten Bilder ohne Durchlauf.
    bool field_clock_covers(int oracle_frame) const {
        return field_clock_ && oracle_frame <= field_clock_->last_frame();
    }
    bool run_to_field(int oracle_frame, int limit) {
        evermore::test::PassClock::At at;
        if (!field_clock_->at(oracle_frame, at)) return false;
        const std::uint32_t want = at.tick - field_base_tick_;
        while (scene().frame() < limit) {
            if (field_ticks_run() > want) return true;
            if (field_ticks_run() == want) {
                if (begun_tick_ != want) begun_frame_ = scene().frame();
                begun_tick_ = want;
                if (scene().frame() >= begun_frame_ + at.frames_after) return true;
            }
            step();
        }
        return false;
    }
    int oracle_ahead() const { return oracle_ahead_; }
    // Bild des Orakels und Skript des ersten Knopfauslösers, den die Karte erkannt hat (-1 bis dahin).
    int trigger_frame() const { return trigger_frame_; }
    std::uint16_t trigger_script() const { return trigger_script_; }
    int field_ticks() const { return field_ticks_; }
    int field_bad() const { return field_bad_; }
    const std::string& field_first() const { return field_first_; }
    // Bild der Engine, das den Stand zeigt, den das Original in Bild oracle_frame zeigt.
    int engine_frame_at(int oracle_frame) const {
        evermore::test::PassClock::At at;
        if (!field_clock_ || !field_clock_->at(oracle_frame, at)) return oracle_frame - oracle_ahead_;
        // Hinter dem Mitschnitt gilt: jedes Bild ein Durchlauf (nichts bekannt über verlorene Takte).
        const int beyond = std::max(0, oracle_frame - field_clock_->last_frame());
        return field_base_frame_ + static_cast<int>(at.tick - field_base_tick_) + beyond;
    }
    // Bild des Orakels, dessen Tasten der Schritt zum Bild engine_frame der Engine liest (Durchlauf base_tick + n).
    int oracle_frame_of(int engine_frame) const {
        if (field_clock_)
            if (const auto f = field_clock_->frame_of(field_base_tick_ +
                                                      static_cast<std::uint32_t>(engine_frame - field_base_frame_)))
                return *f;
        return engine_frame + oracle_ahead_;
    }

private:
    // Durchläufe der Szene seit der Ausrichtung ($0B19) und das Bild, in dem das Original den n-ten davon begann.
    std::uint32_t field_ticks_run() const { return peek_u32(scene_memory(scene()), script::kTick) - field_own_tick_; }
    int oracle_frame_of_tick(std::uint32_t n) const { return field_clock_->frame_of(field_base_tick_ + n).value_or(0); }
    // Figur und Kamera im Abbild der Karte, leer ohne sie.
    std::optional<std::array<int, 4>> field_state() const {
        if (!field_clock_ || scene().kind() != SceneKind::Field) return std::nullopt;
        const Bytes w = static_cast<const FieldStage&>(scene()).wram();
        if (w.empty()) return std::nullopt;
        return std::array<int, 4>{peek_u16(w, kWramBoyX), peek_u16(w, kWramBoyY), peek_u16(w, kWramCamX),
                                  peek_u16(w, kWramCamY)};
    }
    void step() {
        const Scene& s = game_.flow().scene();
        const bool in_intro = s.kind() == SceneKind::Intro;
        if (s.kind() == SceneKind::NameEntry) name_carry_ = s.carry();
        const int input = input_frame(s);
        const auto it = trace_.held.find(input);
        pad_ = it == trace_.held.end() ? 0 : it->second;
        const std::optional<std::array<int, 4>> before = field_state();
        const std::uint32_t pass = field_clock_ ? field_ticks_run() : 0;
        game_.update(keys_, 1);
        // Den Übergang sieht erst der Schritt, der ihn macht (Flow::step wechselt die Szene im selben Schritt).
        const Scene& now = game_.flow().scene();
        if (in_intro && now.kind() == SceneKind::Field) {
            intro_end_ = static_cast<const FieldStage&>(now).handed_over() ? IntroEnd::HandedOver : IntroEnd::Fallback;
            intro_end_frame_ = now.frame();
        }
        takt_.check(now, trace_);
        note_trigger(now);
        if (!field_clock_ || field_ticks_run() == pass) return;
        pass_frame_ = now.frame();
        // Beginnt mit diesem Schritt ein neuer Durchlauf, stand davor der Stand nach dem alten.
        if (before) check_field_tick(*before, pass);
    }
    // Bild des Orakels, dessen Tasten der nächste Schritt liest. Im Ringmenü gibt es keine Durchläufe: ein Schritt
    // ist ein Videobild, gezählt ab dem letzten Durchlauf.
    int input_frame(const Scene& s) const {
        if (!field_clock_) return oracle_frame_of(s.frame() + evermore::test::kTraceInputLead);
        if (s.kind() == SceneKind::Field)
            if (const ScriptMap* map = static_cast<const FieldStage&>(s).script_map(); map && map->in_ring())
                return oracle_frame_of_tick(field_ticks_run()) + s.frame() - pass_frame_ +
                       evermore::test::kTraceInputLead;
        return oracle_frame_of_tick(field_ticks_run() + evermore::test::kTraceInputLead);
    }
    void note_trigger(const Scene& now) {
        if (!field_clock_ || now.kind() != SceneKind::Field || trigger_frame_ >= 0) return;
        const auto& stage = static_cast<const FieldStage&>(now);
        if (!stage.actors()) return;
        for (const FieldEvent& e : stage.actors()->events())
            if (e.kind == FieldEvent::Kind::Button) {
                trigger_frame_ = oracle_frame_of_tick(field_ticks_run());
                trigger_script_ = e.script;
            }
    }
    // Figur und Kamera nach Durchlauf pass gegen trace.csv: im Original steht das am Ende des Bilds vor dem Beginn des
    // nächsten Durchlaufs.
    void check_field_tick(const std::array<int, 4>& got, std::uint32_t pass) {
        const int frame = oracle_frame_of_tick(pass + 1) - 1;
        const Trace::Row* row = trace_.row(frame);
        if (!row || frame > kE2eFieldTaktUntil) return;
        const std::array<int, 4> want = {row->boy_x, row->boy_y, row->cam_x, row->cam_y};
        ++field_ticks_;
        if (got == want) return;
        if (!field_bad_++)
            field_first_ = std::format("Bild {}: Figur {}/{} Kamera {}/{} statt {}/{} {}/{}", frame, got[0], got[1],
                                       got[2], got[3], want[0], want[1], want[2], want[3]);
    }
    // Zufall des Originals vor den Figuren eines Durchlaufs (er dreht ihn in der Leerlaufschleife weiter, davon hängen
    // die Wege der Figuren ab): aus trace.csv der Stand, mit dem sie liefen. Wartet der Durchlauf Bilder, laufen sie im
    // letzten Bild vor dem nächsten.
    void feed_rng(script::Vm& vm) const {
        if (!field_clock_) return;
        const Trace::Row* row = trace_.row(oracle_frame_of_tick(vm.r32(script::kTick) - field_own_tick_ + 1) - 2);
        if (!row || row->rng == 0) return;
        test::set_trace_rng(vm, row->rng);
    }
    GameSetup setup(IntroSeam seam) {
        GameSetup s;
        s.logic_hz = 50;
        s.intro_seam = std::move(seam);
        s.map_seam = [this](script::Vm& vm) { feed_rng(vm); };
        // Gegnerlogik fehlt: im Durchlauf, in dem Y den Ring anfordert, setzen sich die Roboter in Bewegung; sie
        // bekommen ihre Blöcke aus dem Abzug von Prüfpunkt 79.
        s.map_after_seam = [this](script::Vm& vm) {
            if (field_clock_ && oracle_frame_of_tick(vm.r32(script::kTick) - field_own_tick_) == kE2eRingRequestFrame)
                test::set_recorded_robots(vm, ring_wram_);
        };
        return s;
    }
    const Trace& trace_;
    const Bytes ring_wram_;  // WRAM von Prüfpunkt 79
    const KeyMap map_ = KeyMap::defaults();
    std::uint16_t pad_ = 0;
    Game game_;
    debug::KeyDown keys_;
    Takt takt_;
    enum class IntroEnd : std::uint8_t { Running, HandedOver, Fallback } intro_end_ = IntroEnd::Running;
    int intro_end_frame_ = 0;
    int oracle_ahead_ = 0;
    const evermore::test::PassClock* field_clock_ = nullptr;
    std::uint32_t field_base_tick_ = 0;
    int field_base_frame_ = 0;
    int pass_frame_ = 0;  // eigenes Bild, in dem der letzte Durchlauf begann
    int field_ticks_ = 0, field_bad_ = 0;
    std::uint32_t field_own_tick_ = 0;  // $0B19 der Szene an der Ausrichtung
    int trigger_frame_ = -1;
    std::uint16_t trigger_script_ = 0;
    std::string field_first_;
    std::shared_ptr<const SceneCarry> name_carry_;
    bool intro_seen_ = false;
    std::uint32_t begun_tick_ = ~0u;
    int begun_frame_ = 0;
};

void E2eRun::report() const {
    takt_.report();
    if (field_ticks_ > 0)
        std::printf("     Takt Karte 70: Figur und Kamera in %d von %d Durchläufen wie trace.csv%s\n",
                    field_ticks_ - field_bad_, field_ticks_, field_bad_ ? ("; zuerst " + field_first_).c_str() : "");
    if (intro_end_ == IntroEnd::Running)
        std::printf("     Vorspann bis zum letzten Prüfpunkt nicht verlassen\n");
    else
        std::printf("     Vorspann endet in Bild %d: %s\n", intro_end_frame_,
                    intro_handed_over() ? "Übergabe an Karte 70" : "Rückfall des Ablaufs auf Karte 70");
}

// Name des Hundes ($2234) wie an Prüfpunkt 20 des Originals.
void check_dog_name(const E2eRun& run, std::span<const std::uint8_t> want) {
    constexpr std::size_t kDogName = 0x2234, kBytes = 8;  // "The Dog" mit 0
    const SceneCarry* carry = run.name_carry();
    check(carry && carry->memory.size() > kDogName + kBytes &&
              std::equal(want.begin() + kDogName, want.begin() + kDogName + kBytes, carry->memory.begin() + kDogName),
          "Name des Hundes ab $2234 wie im Original");
}

// Bildtakt der Figurenschleife $0F38 beim Verlassen der Namenseingabe: Der Titel des Originals verliert Takte, der
// Ablauf nicht (docs/plan.md); jeder Takt des Titels stellt den Bildtakt einen Schritt weiter ($8FAF7B, Zyklus über
// $8F:B041). Im Ablauf steht er darum genau so viele Schritte weiter, wie er mehr Takte gerechnet hat ($0B19), und
// sonst nirgends anders: mit dem Bildtakt des Originals läuft der ganze Vorspann aus dieser Übergabe Takt für Takt wie
// der Mitschnitt. Der Versatz ändert die Schrittweiten ((Operand + $0F38) >> 2) und damit, wann Figuren ankommen; er
// hängt im Original an der Spielereingabe (wann START kommt), darum gleicht ihn die Prüfnaht an (title_phase_seam).
// Geprüft wird die Übergabe vor der Naht.
void check_title_phase(const E2eRun& run, std::span<const std::uint8_t> want, Bytes rom) {
    const SceneCarry* carry = run.name_carry();
    if (!carry || carry->memory.size() < script::kWramSize) return check(false, "Übergabe der Namenseingabe");
    const auto ticks = [](std::span<const std::uint8_t> m) { return peek_u32(m, script::kTick); };
    const std::uint32_t extra = ticks(carry->memory) - ticks(want);
    const MovementTables tables = read_movement_tables(rom);
    std::uint8_t phase = want[kWramFigurePhase];
    for (std::uint32_t i = 0; i < extra % 4; ++i) phase = next_phase(tables, phase);
    check(carry->memory[kWramFigurePhase] == phase,
          std::format("Bildtakt $0F38 der Übergabe {} = Original {} um {} mehr gerechnete Takte des Titels weiter",
                      carry->memory[kWramFigurePhase], want[kWramFigurePhase], extra));
}

// Prüfnaht (game/flow.h, IntroSeam): der Vorspann bekommt den Bildtakt $0F38 des Originals an Prüfpunkt 20, sonst
// alles aus der eigenen Übergabe.
IntroSeam title_phase_seam(std::uint8_t phase) {
    return [phase](SceneCarry& c) {
        if (c.memory.size() > kWramFigurePhase) c.memory[kWramFigurePhase] = phase;
    };
}

// Was ein Prüfpunkt bedeutet: Pflicht (rot bei jeder Abweichung außer in kE2eOpen) oder nur Bericht.
bool required(const Checkpoint& c, const E2eRun& run) {
    const int field_up_to = run.has_field_clock() ? kE2eFieldUpTo : kE2eFieldUpToWithoutClock;
    return c.number <= kE2eReachedUpTo || (c.number <= field_up_to && run.intro_handed_over());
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
    const bool passes = r.counted_pixels == 0 && !r.memory.counted;
    if (!required(c, run)) {
        if (!passes) std::printf("     nicht Pflicht: %s\n", text.c_str());
        return;
    }
    if (c.number >= kE2ePixelsFrom && c.number <= kE2ePixelsTo)
        check(r.counted_pixels == 0, label + ": Bild pixelgleich, Pflicht");
    if (const OpenCheckpoints* o = open_entry(c.number)) {
        check(!passes, text + (passes ? " (jetzt gleich: aus kE2eOpen nehmen)" : std::format(" (offen: {})", o->why)));
        return;
    }
    check(passes, text);
}

// Alles, was der Ablauftest liest.
struct E2eData {
    Trace trace;
    std::vector<Checkpoint> cps;
    evermore::test::PassClock
        intro_clock;  // Durchläufe des Vorspanns (wie tests/test_intro.cpp), ohne sie nach Bildern
    evermore::test::PassClock field_clock;  // Durchläufe von Karte 70 ab Prüfpunkt 72 (docs/slice.md)
    TitleLag lag;
    std::vector<std::uint8_t> rom;
    std::vector<std::uint8_t> name_wram;  // Prüfpunkt 20: Name eingegeben, gleich danach beginnt der Vorspann
    std::vector<std::uint8_t> ring_wram;  // Prüfpunkt 79: Statusring offen
};

// false mit skip(), wenn etwas Nötiges fehlt.
bool load_e2e_data(const std::string& rom_dir, E2eData& d) {
    const auto missing = [](const std::string& what) {
        skip(what);
        return false;
    };
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    if (!read_trace(oracle / "trace.csv", d.trace)) return missing("trace.csv fehlt unter " + oracle.string());
    d.cps = list_checkpoints(oracle);
    if (d.cps.empty()) return missing("keine Orakel-Prüfpunkte unter " + oracle.string());
    d.intro_clock = evermore::test::PassClock::from_passes(evermore::test::intro_trace_dir(rom_dir) / "passes.txt");
    d.field_clock = evermore::test::PassClock::from_passes(
        evermore::test::dump_dir(rom_dir, "EVERMORE_FIELD_TRACE", std::filesystem::path("field") / "trace-map70") /
        "passes.txt");
    d.lag = read_title_lag(std::filesystem::path(rom_dir).parent_path() / "title" / "oracle" / "nmi.txt");
    if (d.lag.clock.empty()) return missing("title/oracle/nmi.txt fehlt (verlorene Takte des Titels)");
    d.rom = evermore::test::load_europe_rom(rom_dir);
    if (d.rom.empty()) return missing("keine Europa-ROM unter " + rom_dir);
    if (!evermore::test::read_file(oracle / "20-name-junge-eingegeben" / "wram.bin", d.name_wram) ||
        d.name_wram.size() < script::kWramSize)
        return missing("WRAM von Prüfpunkt 20 fehlt unter " + oracle.string());
    if (!evermore::test::read_file(oracle / "79-ring-player-status" / "wram.bin", d.ring_wram))
        return missing("WRAM von Prüfpunkt 79 fehlt unter " + oracle.string());
    return true;
}

// Läuft bis zum Prüfpunkt c; target ist das eigene Bild, das ihn zeigt. false, wenn der Ablauf nicht hinkommt.
bool run_to_checkpoint(E2eRun& run, const E2eData& d, const Checkpoint& c, int& target) {
    target = c.frame - d.lag.lost(c.frame);
    evermore::test::PassClock::At at;
    if (!d.intro_clock.empty() && c.frame <= d.intro_clock.last_frame() && d.intro_clock.at(c.frame, at)) {
        const bool reached = run.run_to_intro(at, d.intro_clock.first_tick(), target);
        target = run.scene().frame();
        if (reached) run.align_to(c.frame, &d.field_clock, checkpoint_tick(c));
        return reached;
    }
    if (run.field_clock_covers(c.frame)) {
        const bool reached = run.run_to_field(c.frame, c.frame);
        target = run.scene().frame();
        return reached;
    }
    target = run.engine_frame_at(target);
    run.run_to(target);
    return run.scene().frame() == target;
}

struct Tally {
    int exact = 0, reached = 0;
};

void visit(E2eRun& run, const E2eData& d, const Checkpoint& c, const std::filesystem::path& out_dir, Tally& tally) {
    int target = 0;
    const bool reached = run_to_checkpoint(run, d, c, target);
    const Scene& s = run.scene();
    if (!reached || s.frame() != target) {
        std::printf("     %02d-%s: nicht erreicht, Ablauf steht in %s bei Bild %d\n", c.number, c.name.c_str(),
                    s.name(), s.frame());
        check(!required(c, run), c.name + ": erreicht");
        return;
    }
    ++tally.reached;
    if (c.number == evermore::test::kSongLoadCheckpoint && !d.intro_clock.knows_song_loads())
        return skip(c.name + ": liegt in einem Liedwechsel, ops.txt neben passes.txt fehlt");
    const Result r = compare(s.ppu(), c, out_dir);
    if (dump_memory()) write_bytes(out_dir / (c.dir.filename().string() + ".wram"), std::as_bytes(scene_memory(s)));
    tally.exact += r.bad_pixels == 0;
    judge(c, run, target, r, s.name());
}

// Karte 70 Takt für Takt (nur mit dem Mitschnitt der Durchläufe).
void check_field_clock(const E2eRun& run) {
    check(run.field_ticks() > 0 && run.field_bad() == 0,
          std::format("Karte 70 Takt für Takt: Figur und Kamera in {} von {} Durchläufen wie trace.csv{}",
                      run.field_ticks() - run.field_bad(), run.field_ticks(),
                      run.field_bad() ? "; zuerst " + run.field_first() : ""));
    check(run.trigger_frame() == kE2eContainerFrame && run.trigger_script() == kE2eContainerScript,
          std::format("Knopfauslöser des Behälters in Bild {} mit Skript ${:04X} erkannt (Orakel: {}, ${:04X})",
                      run.trigger_frame(), run.trigger_script(), kE2eContainerFrame, kE2eContainerScript));
}

}  // namespace

EVERMORE_TEST_DATA(e2e_flow_matches_oracle) {
    E2eData d;
    if (!load_e2e_data(rom_dir, d)) return;
    const GameData data(std::move(d.rom), Sram{});
    E2eRun run(data, d.trace, title_phase_seam(d.name_wram[kWramFigurePhase]), d.ring_wram);
    const auto out_dir = std::filesystem::path(rom_dir).parent_path() / "e2e";
    Tally tally;
    for (const Checkpoint& c : d.cps) visit(run, d, c, out_dir, tally);
    run.report();
    check_title_phase(run, d.name_wram, data.rom());
    check_dog_name(run, d.name_wram);
    check(run.intro_handed_over(), "Karte 70 bekommt die Übergabe des Vorspanns (Karte, Figuren, Textanzeige)");
    std::printf("     erreicht: %d von %zu Prüfpunkten\n", tally.reached, d.cps.size());
    if (d.field_clock.empty())
        return skip(
            "field/trace-map70/passes.txt fehlt: Karte 70 nicht Takt für Takt geprüft (secret-of-evermore-re "
            "tools/field/intro_trace.py, docs/slice.md)");
    check_field_clock(run);
    evermore::test::progress("e2e_checkpoints_pixel_exact", tally.exact, static_cast<long long>(d.cps.size()));
}

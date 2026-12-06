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
// und OAM gegen die Abzüge. Pflicht ist alles bis kE2eReachedUpTo und Karte 70 bis kE2eFieldUpTo, sobald sie die
// Übergabe des regulär beendeten Vorspanns bekommt. Abweichungen in Bild und Speicher zählen außer in benannten
// Bereichen (kE2eAllowed, kE2eAllowedPixels). Pflicht-Prüfpunkte, die noch nicht gleich sind, stehen mit Grund in
// kE2eOpen; ein offener, der den Vergleich besteht, ist rot, bis er aus kE2eOpen genommen wird. Bei Abweichung liegt
// das eigene Bild als <rom-ordner>/../e2e/<prüfpunkt>.png, mit EVERMORE_E2E_DUMP=1 dazu VRAM, CGRAM und OAM jedes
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
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "check.h"
#include "core/bytes.h"
#include "game/checkpoint.h"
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
using evermore::test::skip;

namespace {

// Prüfpunkte bis einschließlich dieser Nummer erreicht der Ablauf heute: Logo, Titel, Namenseingabe und der ganze
// Vorspann bis "Now what?" (72, das Skript von Karte 70 endet). Wächst mit jedem Schritt; dahinter wird nur berichtet.
constexpr int kE2eReachedUpTo = 72;

// Erste spielbare Karte nach dem Vorspann bis einschließlich dieser Nummer (74: der Junge steht beim Behälter, Bild
// 19273, zwei Bilder vor dem Knopf): Pflicht, sobald Karte 70 die Übergabe des regulär beendeten Vorspanns bekommt
// (FieldStage::handed_over); steht dort der Rückfall des Ablaufs (Flow::after_intro), nur Bericht. Ab 75 läuft das
// Skript des Behälters, das die Kartenszene noch nicht startet.
constexpr int kE2eFieldUpTo = 74;

// Karte 70 Takt für Takt: Figur (boy_x, boy_y) und Kamera nach jedem Durchlauf gegen trace.csv, Pflicht bis zu diesem
// Bild des Orakels. Dahinter (B vor dem Behälter in Bild 19275) startet das Original das Skript des Behälters, das die
// Kartenszene noch nicht startet (FieldEvent::Button).
constexpr int kE2eFieldTaktUntil = 19275;
// Der Knopfauslöser des Behälters (B bei (518, 217), Skript $0AA4 aus der Knopfliste, movement.md) wird im selben Bild
// erkannt, in dem das Original sein Skript startet (Mitschnitt ops.txt: Bild 19276 mit $9CC913, das Skript läuft ab
// dem nächsten Durchlauf).
constexpr int kE2eContainerFrame = 19275;
constexpr std::uint16_t kE2eContainerScript = 0x0AA4;

// Pflicht-Prüfpunkte, die im Ablauf noch nicht gleich sind, je Bereich (Nummern, einschließlich) mit dem, was abweicht,
// und der Ursache, soweit bekannt.
struct OpenCheckpoints {
    int first, last;
    std::string_view why;
};
constexpr std::array<OpenCheckpoints, 6> kE2eOpen = {{
    {43, 51, "Fensterkacheln $20CD-$20DB (43 auch ab $205A): Reste eines Textfensters, das Bild ist gleich"},
    {52, 54,
     "wie 44-51, dazu OBJ-Farben: nach dem Laden von Karte 70 (Bild 12552) steht im Original CGRAM 128-255 gleich dem "
     "OBJ-Palettenpuffer $7E6287, im Nachbau fehlen Zeilen 0/1 (129-158, im Puffer schon vor 51) und 209-222; ein "
     "volles Hochladen beim Laden erklärt es nicht (Versuch: dann 157-158 und 193-206 anders), Ursache offen"},
    {55, 55, "Blitz aus dem Zufall der Leerlaufschleife; dazu OBJ-Farben, OBJ-Zeichen ab $E100 und OAM"},
    {56, 58,
     "wie 52 ohne CGRAM 209-222, dazu OAM-Größenbits $202-$208 und OBJ-Zeichen ab $E100; 58 BG-Zeichen ab $A4CA"},
    {59, 67,
     "Tilemaps BG1/BG2 in Zeile 3 auf Karte 70 ($00C0-$00FF, $08C0-$08FF), Fensterkacheln $20CD, OBJ-Farben und "
     "-Zeichen wie 56; 66-67 BG3-Fensterrand in Spalte 0"},
    {68, 74,
     "BG3-Fensterrand $10C1/$1301, OBJ-Farben und -Zeichen wie 59 (ab 70 auch die Kachel der HUD-Figur, OAM $002), "
     "OAM $207-$208; 68 dazu BG1/BG2 $04C9/$0CC9; das Bild ist gleich (ab 72 schon in der Kartenszene)"},
}};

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
constexpr std::array<Allowed, 6> kE2eAllowed = {{
    {Allowed::Where::Vram, 12, 12, 0x0800, 0x0C00, kWhyBolt},  // BG1-Tilemap des Schriftzugs
    {Allowed::Where::Oam, 12, 12, 0x0000, 0x0200, kWhyBolt},   // Blitz-Sprites
    // Zeichen der Blitz-Sprites, danach Reste in unbenutzten Plätzen, bis die Figuren des Vorspanns sie neu belegen
    // (an 23 und 24 noch $D140-$D67F, ab 25 gleich)
    {Allowed::Where::Vram, 12, 24, 0xD000, 0xD800, kWhyBolt},
    {Allowed::Where::Oam, 12, 20, 0x0200, 0x0220, kWhyBolt},  // Größenbits der Blitz-Sprites unter dem Bild
    {Allowed::Where::Vram, 17, 20, 0xAC8A, 0xB33D, kWhyTitlePhase},
    {Allowed::Where::Vram, 21, 74, 0xB0A2, 0xB33D, kWhyTitleRemnant},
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
    // Zustand am Bildende (Spalten boy_x, boy_y, cam_x, cam_y), -1 ohne Zeile
    struct Row {
        int inidisp = -1, boy_x = -1, boy_y = -1, cam_x = -1, cam_y = -1;
    };
    std::map<int, std::uint16_t> held;  // Bild -> Pad-Bits, nur Bilder mit Tasten
    std::vector<Row> rows;              // je Bild
    const Row* row(int frame) const {
        return frame >= 0 && static_cast<std::size_t>(frame) < rows.size() &&
                       rows[static_cast<std::size_t>(frame)].inidisp >= 0
                   ? &rows[static_cast<std::size_t>(frame)]
                   : nullptr;
    }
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
    const int boy_x_col = column(line, "boy_x"), boy_y_col = column(line, "boy_y");
    const int cam_x_col = column(line, "cam_x"), cam_y_col = column(line, "cam_y");
    if (held_col <= 0 || inidisp_col <= 0 || boy_x_col <= 0 || boy_y_col <= 0 || cam_x_col <= 0 || cam_y_col <= 0)
        return false;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string cell;
        int frame = -1, held = 0;
        Trace::Row row;
        for (int i = 0; std::getline(s, cell, ','); ++i) {
            if (i == 0) frame = std::stoi(cell);
            if (i == held_col) held = std::stoi(cell);
            if (i == inidisp_col) row.inidisp = std::stoi(cell);
            if (i == boy_x_col) row.boy_x = std::stoi(cell);
            if (i == boy_y_col) row.boy_y = std::stoi(cell);
            if (i == cam_x_col) row.cam_x = std::stoi(cell);
            if (i == cam_y_col) row.cam_y = std::stoi(cell);
            if (i >= std::max({held_col, inidisp_col, boy_x_col, boy_y_col, cam_x_col, cam_y_col})) break;
        }
        if (frame < 0) continue;
        if (static_cast<std::size_t>(frame) >= out.rows.size()) out.rows.resize(frame + 1u);
        out.rows[static_cast<std::size_t>(frame)] = row;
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
    if (r.bad_pixels != 0) save_png(img, std::filesystem::path(base).concat(".png").wstring());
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

// Zähler $0B19 des Originals an einem Prüfpunkt (WRAM-Abzug).
std::uint32_t checkpoint_tick(const Checkpoint& c) {
    std::vector<std::uint8_t> wram;
    if (!evermore::test::read_file(c.dir / "wram.bin", wram) || wram.size() < script::kWramSize) return 0;
    return peek_u32(wram, script::kTick);
}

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
    E2eRun(const GameData& data, const Trace& trace, IntroSeam seam)
        : trace_(trace),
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
        field_clock_ = clock;
        field_base_tick_ = base_tick;
        field_base_frame_ = scene().frame();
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
        if (!field_clock_) return engine_frame + oracle_ahead_;
        return field_clock_->frame_of(field_base_tick_ + static_cast<std::uint32_t>(engine_frame - field_base_frame_));
    }
    // Zähler $0B19 des Durchlaufs, den die Szene zuletzt gerechnet hat, im Takt des Originals.
    std::uint32_t tick() const {
        return field_base_tick_ + static_cast<std::uint32_t>(scene().frame() - field_base_frame_);
    }

private:
    void step() {
        const Scene& s = game_.flow().scene();
        const bool in_intro = s.kind() == SceneKind::Intro;
        if (s.kind() == SceneKind::NameEntry) name_carry_ = s.carry();
        const auto it = trace_.held.find(oracle_frame_of(s.frame() + evermore::test::kTraceInputLead));
        pad_ = it == trace_.held.end() ? 0 : it->second;
        game_.update(keys_, 1);
        // Den Übergang sieht erst der Schritt, der ihn macht (Flow::step wechselt die Szene im selben Schritt).
        const Scene& now = game_.flow().scene();
        if (in_intro && now.kind() == SceneKind::Field) {
            intro_end_ = static_cast<const FieldStage&>(now).handed_over() ? IntroEnd::HandedOver : IntroEnd::Fallback;
            intro_end_frame_ = now.frame();
        }
        takt_.check(now, trace_);
        check_field_tick(now);
    }
    // Figur und Kamera nach einem Durchlauf der Karte gegen trace.csv: nach Durchlauf n steht im Original, was am Ende
    // des Bilds vor dem Beginn von Durchlauf n + 1 abgelegt ist.
    void check_field_tick(const Scene& now) {
        if (!field_clock_ || now.kind() != SceneKind::Field) return;
        const auto& stage = static_cast<const FieldStage&>(now);
        if (!stage.actors()) return;
        for (const FieldEvent& e : stage.actors()->events())
            if (e.kind == FieldEvent::Kind::Button && trigger_frame_ < 0) {
                trigger_frame_ = field_clock_->frame_of(tick());
                trigger_script_ = e.script;
            }
        const int frame = field_clock_->frame_of(tick() + 1) - 1;
        const Trace::Row* row = trace_.row(frame);
        if (!row || frame > kE2eFieldTaktUntil) return;
        const Bytes w = stage.wram();
        const std::array<int, 4> got = {peek_u16(w, kWramBoyX), peek_u16(w, kWramBoyY), peek_u16(w, kWramCamX),
                                        peek_u16(w, kWramCamY)};
        const std::array<int, 4> want = {row->boy_x, row->boy_y, row->cam_x, row->cam_y};
        ++field_ticks_;
        if (got == want) return;
        if (!field_bad_++)
            field_first_ = std::format("Bild {}: Figur {}/{} Kamera {}/{} statt {}/{} {}/{}", frame, got[0], got[1],
                                       got[2], got[3], want[0], want[1], want[2], want[3]);
    }
    static GameSetup setup(IntroSeam seam) {
        GameSetup s;
        s.logic_hz = 50;
        s.intro_seam = std::move(seam);
        return s;
    }
    const Trace& trace_;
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
    int field_ticks_ = 0, field_bad_ = 0;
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
    return c.number <= kE2eReachedUpTo || (c.number <= kE2eFieldUpTo && run.intro_handed_over());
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
    if (const OpenCheckpoints* o = open_entry(c.number)) {
        check(!passes, text + (passes ? " (jetzt gleich: aus kE2eOpen nehmen)" : std::format(" (offen: {})", o->why)));
        return;
    }
    check(passes, text);
}

}  // namespace

EVERMORE_TEST_DATA(e2e_flow_matches_oracle) {
    const auto oracle = evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
    Trace trace;
    if (!read_trace(oracle / "trace.csv", trace)) return skip("trace.csv fehlt unter " + oracle.string());
    const std::vector<Checkpoint> cps = list_checkpoints(oracle);
    if (cps.empty()) return skip("keine Orakel-Prüfpunkte unter " + oracle.string());
    // Vorspann: Takt für Takt über den Durchlauf-Mitschnitt (wie tests/test_intro.cpp); ohne ihn nach Bildern.
    const auto intro_clock =
        evermore::test::PassClock::from_passes(evermore::test::intro_trace_dir(rom_dir) / "passes.txt");
    const auto field_clock = evermore::test::PassClock::from_passes(
        evermore::test::dump_dir(rom_dir, "EVERMORE_FIELD_TRACE", std::filesystem::path("field") / "trace-map70") /
        "passes.txt");
    const TitleLag lag = read_title_lag(std::filesystem::path(rom_dir).parent_path() / "title" / "oracle" / "nmi.txt");
    if (lag.clock.empty()) return skip("title/oracle/nmi.txt fehlt (verlorene Takte des Titels)");
    auto rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return skip("keine Europa-ROM unter " + rom_dir);
    std::vector<std::uint8_t> name_wram;  // Prüfpunkt 20: Name eingegeben, gleich danach beginnt der Vorspann
    if (!evermore::test::read_file(oracle / "20-name-junge-eingegeben" / "wram.bin", name_wram) ||
        name_wram.size() < script::kWramSize)
        return skip("WRAM von Prüfpunkt 20 fehlt unter " + oracle.string());
    const GameData data(std::move(rom), Sram{});
    E2eRun run(data, trace, title_phase_seam(name_wram[kWramFigurePhase]));
    const auto out_dir = std::filesystem::path(rom_dir).parent_path() / "e2e";
    int exact = 0, reached = 0;
    for (const Checkpoint& c : cps) {
        int target = c.frame - lag.lost(c.frame);
        evermore::test::PassClock::At at;
        bool reached_here = true;
        if (!intro_clock.empty() && c.frame <= intro_clock.last_frame() && intro_clock.at(c.frame, at)) {
            reached_here = run.run_to_intro(at, intro_clock.first_tick(), target);
            target = run.scene().frame();
            if (reached_here) run.align_to(c.frame, &field_clock, checkpoint_tick(c));
        } else {
            target = run.engine_frame_at(c.frame - lag.lost(c.frame));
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
        if (dump_memory()) write_bytes(out_dir / (c.dir.filename().string() + ".wram"), std::as_bytes(scene_memory(s)));
        exact += r.bad_pixels == 0;
        judge(c, run, target, r, s.name());
    }
    run.report();
    if (!field_clock.empty())
        check(run.field_ticks() > 0 && run.field_bad() == 0,
              std::format("Karte 70 Takt für Takt: Figur und Kamera in {} von {} Durchläufen wie trace.csv{}",
                          run.field_ticks() - run.field_bad(), run.field_ticks(),
                          run.field_bad() ? "; zuerst " + run.field_first() : ""));
    if (!field_clock.empty())
        check(run.trigger_frame() == kE2eContainerFrame && run.trigger_script() == kE2eContainerScript,
              std::format("Knopfauslöser des Behälters in Bild {} mit Skript ${:04X} erkannt (Orakel: {}, ${:04X})",
                          run.trigger_frame(), run.trigger_script(), kE2eContainerFrame, kE2eContainerScript));
    check_title_phase(run, name_wram, data.rom());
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

// Uhr der Karte (tests/support.h, PassClock::frame_of): Bild, in dem ein Durchlauf begonnen hat; verlorene Takte sind
// Lücken zwischen den Bildern, vor und nach dem Mitschnitt zählt jedes Bild einen Durchlauf.
EVERMORE_TEST(e2e_pass_clock_frame_of) {
    evermore::test::PassClock c;
    c.add(10, 100);
    c.add(11, 101);
    c.add(14, 102);  // drei Bilder ohne Durchlauf
    c.add(15, 103);
    check(c.frame_of(101) == 11 && c.frame_of(102) == 14 && c.frame_of(103) == 15, "Durchläufe im Mitschnitt");
    check(c.frame_of(99) == 9 && c.frame_of(98) == 8, "davor jedes Bild ein Durchlauf");
    check(c.frame_of(105) == 17, "dahinter jedes Bild ein Durchlauf");
    evermore::test::PassClock::At at;
    check(c.at(13, at) && at.tick == 101 && at.frames_after == 2, "Bild 13 liegt im Durchlauf, der in Bild 11 begann");
}

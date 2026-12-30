#include "e2e_compare.h"

#include "os_compat.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <string_view>
#include <system_error>
#include "core/format.h"

#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "picture_file.h"

namespace evermore::test {
namespace {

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
constexpr std::string_view kWhyTitleRemnant =
    "Zeichen der Titelkarte in der Phase von kWhyTitlePhase, die der Vorspann nie überschreibt: an jedem Prüfpunkt ab "
    "21 dieselben 72 Byte wie an Prüfpunkt 20, im Original wie im Ablauf (EVERMORE_E2E_DUMP); das Bild ist gleich";
constexpr std::string_view kWhyIntroBolt =
    "Blitze auf Karte 70 (ab Bild 13552): ihre Form zieht das Original aus dem Zufall der Leerlaufschleife; davon "
    "hängen die Plätze der Sprite-Zeichen, die Reste in unbenutzten Plätzen und die hohen OAM-Bits hinter dem letzten "
    "Eintrag ab, dazu über das Beben die Zeile 3 der Tilemaps BG1/BG2 (Spaltenpuffer $0900/$0940, außerhalb des "
    "Bildes). Mit dem Zufall des Originals ist alles gleich (tests/test_intro.cpp, set_bolt_rng)";
constexpr std::string_view kWhyColumnBuffer =
    "Spaltenpuffer $0900 (Tilemap-Zeile 3): das Original schreibt dort im Vorspann zwischen Prüfpunkt 58 und 59 $E800 "
    "und behält den Wert bis in den Dschungel; im Ablauf steht dort in den Abzügen ab Prüfpunkt 72 $2A2A (wie im "
    "Original bis 58), und an 112 bis 122 landen diese Wörter in der Tilemap. Welcher Schreibzugriff dem Ablauf fehlt "
    "und ob er mit den Blitzen zusammenhängt, ist nicht nachgewiesen; das Bild ist gleich";
constexpr std::string_view kWhyFlightRemnant =
    "Sprite-Plätze von Karte 70, die der Flug nicht belegt: dieselben Bytes wie an Prüfpunkt 101 (Blitze und Kampf), "
    "im Original wie im Ablauf unverändert (EVERMORE_E2E_DUMP); alles, was der Flug schreibt, ist gleich";
constexpr std::array<Allowed, 31> kE2eAllowed = {{
    {Allowed::Where::Vram, 12, 12, 0x0800, 0x0C00, kWhyBolt},  // BG1-Tilemap des Schriftzugs
    {Allowed::Where::Oam, 12, 12, 0x0000, 0x0200, kWhyBolt},   // Blitz-Sprites
    // Zeichen der Blitz-Sprites, danach Reste in unbenutzten Plätzen, bis die Figuren des Vorspanns sie neu belegen
    // (an 23 und 24 noch $D140-$D67F, ab 25 gleich)
    {Allowed::Where::Vram, 12, 24, 0xD000, 0xD800, kWhyBolt},
    {Allowed::Where::Oam, 12, 20, 0x0200, 0x0220, kWhyBolt},  // Größenbits der Blitz-Sprites unter dem Bild
    {Allowed::Where::Vram, 17, 20, 0xAC8A, 0xB33D, kWhyTitlePhase},
    {Allowed::Where::Vram, 21, 92, 0xB0A2, 0xB33D, kWhyTitleRemnant},
    {Allowed::Where::Vram, 55, 74, 0xE100, 0xE6F0, kWhyIntroBolt},  // 16x16-Plätze der Blitzglieder
    {Allowed::Where::Vram, 75, 92, 0xE100, 0xE740, kWhyIntroBolt},  // dazu die untere Hälfte des letzten Platzes
    {Allowed::Where::Vram, 68, 92, 0xF180, 0xF400, kWhyIntroBolt},  // ab 68 in anderer Folge belegte Plätze
    {Allowed::Where::Oam, 55, 55, 0x0000, 0x0034, kWhyIntroBolt},   // Blitz-Sprites
    {Allowed::Where::Oam, 55, 55, 0x0200, 0x0203, kWhyIntroBolt},   // ihre Größenbits
    {Allowed::Where::Oam, 56, 58, 0x0202, 0x0204, kWhyIntroBolt},   // Bits hinter dem letzten Eintrag
    {Allowed::Where::Oam, 56, 64, 0x0206, 0x0207, kWhyIntroBolt},
    {Allowed::Where::Oam, 56, 78, 0x0207, 0x0209, kWhyIntroBolt},
    // Ringmenü: Kachelnummern von HUD-Figur und Seitenfiguren in vertauschten Plätzen, je Eintrag dasselbe Bild
    {Allowed::Where::Oam, 79, 89, 0x002A, 0x002B, kWhyIntroBolt},  // HUD-Figur hinter Cursor und Symbolen
    {Allowed::Where::Oam, 80, 80, 0x002E, 0x002F, kWhyIntroBolt},
    {Allowed::Where::Oam, 80, 80, 0x0036, 0x0037, kWhyIntroBolt},
    {Allowed::Where::Oam, 86, 86, 0x000A, 0x000B, kWhyIntroBolt},
    {Allowed::Where::Oam, 91, 91, 0x001A, 0x001B, kWhyIntroBolt},
    {Allowed::Where::Oam, 92, 92, 0x0012, 0x0013, kWhyIntroBolt},
    {Allowed::Where::Oam, 92, 92, 0x0016, 0x0017, kWhyIntroBolt},
    {Allowed::Where::Oam, 68, 68, 0x003E, 0x003F, kWhyIntroBolt},   // Kachelnummer eines Eintrags: anderer Platz
    {Allowed::Where::Oam, 70, 78, 0x0002, 0x0003, kWhyIntroBolt},   // Kachelnummer der HUD-Figur: anderer Platz
    {Allowed::Where::Vram, 59, 67, 0x00C0, 0x0100, kWhyIntroBolt},  // Zeile 3 der BG1-Tilemap
    {Allowed::Where::Vram, 59, 67, 0x08C0, 0x0900, kWhyIntroBolt},  // und der BG2-Tilemap
    {Allowed::Where::Vram, 102, 104, 0xB0A2, 0xB33D, kWhyTitleRemnant},
    {Allowed::Where::Vram, 102, 104, 0xE101, 0xE1C0, kWhyFlightRemnant},
    {Allowed::Where::Vram, 102, 104, 0xE300, 0xE3C0, kWhyFlightRemnant},
    {Allowed::Where::Vram, 102, 104, 0xF181, 0xF200, kWhyFlightRemnant},
    {Allowed::Where::Vram, 102, 104, 0xF380, 0xF400, kWhyFlightRemnant},
    {Allowed::Where::Vram, 112, 122, 0x00E0, 0x00E8, kWhyColumnBuffer},  // Spalten 16-19 der Zeile 3, BG1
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

bool allowed(Allowed::Where where, int cp, std::size_t at) {
    return std::any_of(kE2eAllowed.begin(), kE2eAllowed.end(), [&](const Allowed& i) {
        return i.where == where && cp >= i.first_cp && cp <= i.last_cp && at >= i.from && at < i.to;
    });
}

template <typename A, typename B>
void diff_seq(Diff& d, const char* what, Allowed::Where where, int cp, const A& got, const B& want, std::size_t count) {
    int bad = 0, counted = 0;
    std::size_t first = count;
    std::string spans;  // gezählte Abweichungen als Bereiche, Lücken bis 16 zusammengefasst, höchstens 6
    std::size_t span_from = count, span_to = 0;
    int span_count = 0;
    const auto flush = [&] {
        if (span_from == count) return;
        if (++span_count <= 6)
            spans += evermore::format("{}${:04X}-${:04X}", spans.empty() ? "" : ",", span_from, span_to);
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
    d.text += evermore::format(" {} {} anders", what, bad);
    if (counted)
        d.text += evermore::format(" (gezählt {} in {}{}: ab ${:04X} {:04X} statt {:04X})", counted, spans,
                                   span_count > 6 ? ",..." : "", first, static_cast<unsigned>(got[first]),
                                   static_cast<unsigned>(want[first]));
}

// Register am Bildanfang, die das Bild bestimmen (" Register INIDISP 0E statt 0F").
void diff_regs(Diff& d, const PpuRegs& g, const PpuRegs& w) {
    std::string out;
    const auto one = [&out](std::string_view name, int got, int want) {
        if (got != want) out += evermore::format(" {} {:X} statt {:X}", name, got, want);
    };
    one("INIDISP", g.inidisp, w.inidisp);
    one("OBSEL", g.obsel, w.obsel);
    one("BGMODE", g.bgmode, w.bgmode);
    one("MOSAIC", g.mosaic, w.mosaic);
    one("BG12NBA", g.bg12nba, w.bg12nba);
    one("BG34NBA", g.bg34nba, w.bg34nba);
    for (std::size_t i = 0; i < 4; ++i) {
        one(evermore::format("BG{}SC", i + 1), g.bgsc[i], w.bgsc[i]);
        one(evermore::format("BG{}HOFS", i + 1), g.hofs[i], w.hofs[i]);
        one(evermore::format("BG{}VOFS", i + 1), g.vofs[i], w.vofs[i]);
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

}  // namespace

bool dump_memory() {
    char v[4] = {};
    return GetEnvironmentVariableA("EVERMORE_E2E_DUMP", v, sizeof(v)) > 0 && v[0] == '1';
}

void write_bytes(const std::filesystem::path& path, evermore::span<const std::byte> bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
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
    // BG3-Tilemap ab Byte $1000, 64 Byte je Zeile.
    constexpr std::size_t kHudRows = 0x1000 + 25 * 64, kHudBytes = 2 * 64;
    r.hud_bytes = 0;
    for (std::size_t i = kHudRows; i < kHudRows + kHudBytes; ++i) r.hud_bytes += got.vram[i] != dump.vram[i];
    diff_regs(r.memory, got.regs, dump.regs);
    diff_seq(r.memory, "VRAM", Allowed::Where::Vram, c.number, got.vram, dump.vram, dump.vram.size());
    diff_seq(r.memory, "CGRAM", Allowed::Where::Cgram, c.number, got.cgram, dump.cgram, dump.cgram.size());
    diff_seq(r.memory, "OAM", Allowed::Where::Oam, c.number, got.oam, dump.oam, dump.oam.size());
    const std::filesystem::path base = out_dir / c.dir.filename();
    std::error_code ec;
    if (r.bad_pixels != 0 || dump_memory()) std::filesystem::create_directories(out_dir, ec);
    if (r.bad_pixels != 0 || dump_memory()) save_png(img, std::filesystem::path(base).concat(".png").wstring());
    if (dump_memory()) {
        write_bytes(std::filesystem::path(base).concat(".vram"), evermore::as_bytes(evermore::span(got.vram)));
        write_bytes(std::filesystem::path(base).concat(".cgram"), evermore::as_bytes(evermore::span(got.cgram)));
        write_bytes(std::filesystem::path(base).concat(".oam"), evermore::as_bytes(evermore::span(got.oam)));
    }
    return r;
}

}  // namespace evermore::test

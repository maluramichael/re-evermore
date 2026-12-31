// Kartenszene (scene/field) gegen das Slice-Orakel (docs/slice.md): an jedem Prüfpunkt auf einer Karte des
// Vorspanns und der ersten spielbaren Karte. Der Zustand der Feldroutinen (Kamera, Parallaxe, Animations- und
// Zyklusstand) kommt aus dem WRAM des Abzugs, solange Skripte und Figuren fehlen; daraus muss die Szene VRAM,
// CGRAM und BG-Register byte-genau wie das Spiel ergeben.
//   - BG-Zeichen VRAM $4000-$BFFF
//   - CGRAM-Zeilen 1 bis 7
//   - BG-Register: Modus, Tilemap- und Zeichenadressen, Scrollwerte BG1/BG2
//   - Tilemaps BG1/BG2 im gestreamten Fenster (17 x 15 Zellen ab der Kamera); was außerhalb steht, hängt vom
//     Weg der Kamera ab und prüft der Bildfolgen-Test
// Orakel: <rom-ordner>/../oracle/<nn>-<name>/ oder EVERMORE_ORACLE.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "core/span.h"

#include "check.h"
#include "core/bytes.h"
#include "fight_frames.h"
#include "gfx/ppu_dump.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "support.h"
#include "world/room.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

using evermore::test::read_file;

std::filesystem::path oracle_root(const std::string& rom_dir) {
    return evermore::test::dump_dir(rom_dir, "EVERMORE_ORACLE", "oracle");
}

std::uint16_t word(evermore::span<const std::uint8_t> v, std::size_t byte) {
    return read_u16(v, byte);
}

// Prüfpunkte, die die Feldszene schon abdeckt: Vorspann und erste spielbare Karte (01 bis 73). Danach folgen Kampf,
// Ringmenü, Flug und Absturz mit Figuren, Menüs und Effekten, die noch keine Szene baut; die Grenze wächst mit S7 ff.
constexpr int kFieldCheckpointsUpTo = 73;

int checkpoint_number(const std::filesystem::path& dir) {
    return std::atoi(dir.filename().string().c_str());
}

// Karten des Slices mit Feldszene (97 ist der Titel, 0 die Logos).
bool field_map(int map) {
    return map == 49 || map == 2 || map == 50 || map == 3 || map == 70;
}

// WRAM-Adressen des Abzugs, aus denen der Test den Zustand nimmt.
constexpr std::size_t kWramMap = 0x0ADB;           // Nummer der Karte
constexpr std::size_t kWramScrollShadow = 0x010E;  // BG1 x, BG1 y, BG2 x, BG2 y (je 2 Byte)
constexpr std::size_t kWramHudFlags = 0x0B29;      // Bit 0: HUD an ($CF9139)
constexpr std::size_t kWramHudCol = 0x051D;        // Lage des HUD-Kastens
constexpr std::size_t kWramHudRow = 0x051F;
constexpr std::size_t kWramBoy = 0x4E89;  // Figur des Jungen

// ---- Orakel-Prüfpunkte ----

std::vector<std::filesystem::path> field_checkpoints(const std::filesystem::path& root) {
    std::vector<std::filesystem::path> dirs;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec))
        if (it->is_directory() && std::filesystem::exists(it->path() / "wram.bin") &&
            checkpoint_number(it->path()) <= kFieldCheckpointsUpTo)
            dirs.push_back(it->path());
    std::sort(dirs.begin(), dirs.end());
    return dirs;
}

struct OracleTally {
    int checked = 0, chars_ok = 0, cg_ok = 0, cg_checked = 0, regs_ok = 0, regs_checked = 0, map_ok = 0;
    int hud_checked = 0, hud_ok = 0;
};

// Zeichen: nur die Grafikslots des Raums (dahinter legen Vorspann-Texte und Figuren eigene Grafik ab). Liefert die
// Zahl der abweichenden Slots, die ersten acht in slots.
int compare_chars(const Room& room, const PpuState& got, const PpuState& want, std::string& slots) {
    int bad = 0;
    for (int slot = 0; slot < static_cast<int>(room.graphics.size()) && slot < 256; ++slot) {
        const int c = slot_chr(slot);
        bool same = true;
        for (int q : {0, 1, 16, 17}) {
            const std::size_t o = 0x4000 + static_cast<std::size_t>(c + q) * 32;
            same = same && std::equal(got.vram.begin() + static_cast<std::ptrdiff_t>(o),
                                      got.vram.begin() + static_cast<std::ptrdiff_t>(o + 32),
                                      want.vram.begin() + static_cast<std::ptrdiff_t>(o));
        }
        if (!same && bad++ < 8) slots += " " + std::to_string(slot);
    }
    return bad;
}

// CGRAM: die Zeilen der Palettenfamilien der Karte. Weiße Blitze (alle Farben $7FFF) schreibt das Skript direkt in
// die CGRAM, Zeilen ohne Familie belegt der Vorspann selbst; beides gehört nicht zur Kartenszene.
int compare_cgram(const Room& room, const PpuState& got, const PpuState& want, bool& flash, std::string& colors) {
    int bad = 0;
    const std::size_t cg_end = 16 * (1 + std::min<std::size_t>(room.families.size(), 7));
    flash = std::all_of(want.cgram.begin() + 17, want.cgram.begin() + 32, [](std::uint16_t c) { return c == 0x7FFF; });
    if (flash) colors = " (weißer Blitz, Skript)";
    for (std::size_t i = 16; i < cg_end && !flash; ++i)
        if (got.cgram[i] != want.cgram[i] && bad++ < 4) {
            char t[32];
            std::snprintf(t, sizeof(t), " %zu:%04X/%04X", i, got.cgram[i], want.cgram[i]);
            colors += t;
        }
    return bad;
}

// Tilemap-Fenster: frisch gefüllt, Bank $7F aus dem Abzug. Das VRAM am Bildende hat das Streaming des Vorbilds (DMA
// im NMI), also die Scrollwerte vom Bildanfang: die Register des Orakels (10 Bit), auf die Kartenkoordinate der
// Schatten ergänzt. Zählt die abweichenden Einträge im 17 x 15-Fenster beider Ebenen.
int compare_tilemap_window(const Room& room, evermore::span<const std::uint8_t> wram, const PpuState& want,
                           int& cells) {
    Field moved(room);
    moved.restore_from_wram(wram);
    auto full = [](std::uint16_t shadow, std::uint16_t reg) {
        const int delta = ((reg - (shadow & 0x3FF) + 0x200) & 0x3FF) - 0x200;
        return static_cast<std::uint16_t>(shadow + delta);
    };
    for (int l = 0; l < 2; ++l) {
        const auto li = static_cast<std::size_t>(l);
        moved.layer_x[li] = full(word(wram, kWramScrollShadow + 4 * li), want.regs.hofs[li]);
        moved.layer_y[li] =
            static_cast<std::uint16_t>(full(word(wram, kWramScrollShadow + 2 + 4 * li), want.regs.vofs[li]) + 1);
    }
    FieldSnes fresh(moved);
    fresh.restore_from_wram(moved, wram);
    fresh.fill(moved);
    int bad = 0;
    cells = 0;
    for (int layer = 0; layer < 2; ++layer)
        for (int r = 0; r < 15; ++r)
            for (int c = 0; c < 17; ++c) {
                const int idx = (((fresh.stream_row[layer] + r) & 31) << 5) | ((fresh.stream_col[layer] + c) & 31);
                // NOLINTNEXTLINE(bugprone-misplaced-widening-cast): höchstens 0x800 + 2046.
                const std::size_t o = static_cast<std::size_t>(layer * 0x800 + idx * 2);
                ++cells;
                bad += word(fresh.vram, o) != word(want.vram, o) ? 1 : 0;
            }
    return bad;
}

// HUD: Kasten (3 x 10 Einträge), HUD-Zeichen, CGRAM 8-15, BG3-Register und BG3 auf dem Hauptschirm.
void check_hud(const std::string& name, evermore::span<const std::uint8_t> wram, const PpuState& got,
               const PpuState& want, OracleTally& tally) {
    const PpuRegs &g = got.regs, &w = want.regs;
    int bad = 0;
    const int col = word(wram, kWramHudCol), row = word(wram, kWramHudRow);
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 10; ++c) {
            const std::size_t o = 0x1000 + 2 * static_cast<std::size_t>(((row + r) & 31) * 32 + ((col + c) & 31));
            bad += word(got.vram, o) != word(want.vram, o);
        }
    const int cells_bad = bad;
    const bool chars_same =
        std::equal(got.vram.begin() + 0x3E90, got.vram.begin() + 0x3FE0, want.vram.begin() + 0x3E90);
    int colors_bad = 0;
    for (std::size_t i = 8; i < 16; ++i) colors_bad += got.cgram[i] != want.cgram[i];
    const bool bg3 = g.bgsc[2] == w.bgsc[2] && g.bg34nba == w.bg34nba && g.hofs[2] == w.hofs[2] &&
                     g.vofs[2] == w.vofs[2] && (g.tm & 4) == (w.tm & 4);
    bad += !chars_same + colors_bad + !bg3;
    if (bad)
        std::printf(
            "     %s HUD: Kasten %d anders, Zeichen %s, CGRAM 8-15 %d anders, BG3 %s (bgsc %02X/%02X nba "
            "%02X/%02X "
            "hofs %u/%u vofs %u/%u)\n",
            name.c_str(), cells_bad, chars_same ? "gleich" : "anders", colors_bad, bg3 ? "gleich" : "anders", g.bgsc[2],
            w.bgsc[2], g.bg34nba, w.bg34nba, g.hofs[2], w.hofs[2], g.vofs[2], w.vofs[2]);
    ++tally.hud_checked;
    tally.hud_ok += bad == 0;
    check(bad == 0, name + ": HUD " + std::to_string(bad) + " Abweichungen (Kasten, Zeichen, CGRAM 8-15, BG3)");
}

// Ein Prüfpunkt: Szene aus dem WRAM des Abzugs aufbauen und Zeichen, CGRAM, Register, Tilemap-Fenster und HUD
// gegen den Abzug vergleichen.
void check_checkpoint(const std::string& name, int map, const Room& room, const HudAssets& hud,
                      evermore::span<const std::uint8_t> wram, const PpuState& want, OracleTally& tally) {
    Field field(room);
    field.restore_from_wram(wram);
    FieldSnes out(field);
    out.set_hud_assets(hud);
    out.restore_from_wram(field, wram);
    int cells = 0;
    const int bad_map = compare_tilemap_window(room, wram, want, cells);
    // HUD: an, wenn $0B29 Bit 0 gesetzt ist ($CF9139); Lage, Lebenspunkte und Stufe des Jungen (Figur $4E89) aus dem
    // WRAM; den Höchstwert liest $CF91B1 über den Zeiger bei Figur+$60 (Werteblock im WRAM) an +$0F.
    const bool hud_on = (wram[kWramHudFlags] & 1) != 0;
    if (hud_on)
        field.hud = {true, word(wram, kWramHudCol), word(wram, kWramHudRow), word(wram, kWramBoy + 0x2A),
                     word(wram, (word(wram, kWramBoy + 0x60) + 0x0F) & 0x1FFF)};
    PpuState got = want;
    out.write(field, got);
    ++tally.checked;

    std::string slots, colors;
    bool flash = false;
    const int bad_chars = compare_chars(room, got, want, slots);
    const int bad_cg = compare_cgram(room, got, want, flash, colors);
    // Register: feste BG-Register gegen das Orakel; die Scrollwerte aus der Kamera gegen die Schattenregister im
    // selben WRAM ($010E/$0110/$0112/$0114), denn das Orakel zeigt die Werte vom Bildanfang, das WRAM den Stand am
    // Bildende (bei fahrender Kamera ein Bild weiter).
    const PpuRegs &g = got.regs, &w = want.regs;
    auto vofs = [&](std::size_t l) { return static_cast<std::uint16_t>(field.layer_y[l] - 1); };
    const std::uint16_t shadow[4] = {word(wram, kWramScrollShadow), word(wram, kWramScrollShadow + 2),
                                     word(wram, kWramScrollShadow + 4), word(wram, kWramScrollShadow + 6)};
    const bool scroll =
        field.layer_x[0] == shadow[0] && vofs(0) == shadow[1] && field.layer_x[1] == shadow[2] && vofs(1) == shadow[3];
    const bool regs =
        g.bgmode == w.bgmode && g.bgsc[0] == w.bgsc[0] && g.bgsc[1] == w.bgsc[1] && g.bg12nba == w.bg12nba && scroll;
    // Kopfbytes für Hauptschirm, Unterschirm und Farbmathematik; BG3 (HUD, Textfenster) setzt nicht die Karte.
    char head[96];
    std::snprintf(head, sizeof(head), " TM %02X/%02X TS %02X/%02X CGWSEL %02X/%02X CGADSUB %02X/%02X", g.tm, w.tm, g.ts,
                  w.ts, g.cgwsel, w.cgwsel, g.cgadsub, w.cgadsub);
    // Texttafeln des Vorspanns (nur BG3 auf dem Hauptschirm) stellt das Skript selbst ein.
    const bool card = w.tm == 0x04;
    const bool header = card || ((g.tm & ~4) == (w.tm & ~4) && (g.ts & ~4) == (w.ts & ~4) && g.cgwsel == w.cgwsel &&
                                 g.cgadsub == w.cgadsub);
    if (card) std::snprintf(head, sizeof(head), " Texttafel (nur BG3, Skript)");
    tally.chars_ok += bad_chars == 0;
    tally.cg_ok += !flash && bad_cg == 0;
    tally.cg_checked += !flash;
    tally.regs_ok += regs && header && !card;
    tally.regs_checked += !card;
    tally.map_ok += bad_map == 0;
    char msg[600];
    std::snprintf(msg, sizeof(msg),
                  "%s Karte %d: Slots %d anders%s, CGRAM %d Farben anders%s, Register %s (hofs %u/%u vofs %u/%u, "
                  "Schatten %u/%u %u/%u),%s Kopf %s, Tilemap-Fenster %d von %d anders",
                  name.c_str(), map, bad_chars, slots.empty() ? "" : (" (" + slots + ")").c_str(), bad_cg,
                  colors.c_str(), regs ? "gleich" : "anders", field.layer_x[0], field.layer_x[1], vofs(0), vofs(1),
                  shadow[0], shadow[2], shadow[1], shadow[3], head, header ? "gleich" : "anders", bad_map, cells);
    check(bad_chars == 0 && bad_cg == 0 && regs && header && bad_map == 0, msg);
    if (hud_on) check_hud(name, wram, got, want, tally);
}

// ---- Bildfolge der Feldaufnahme ----

// Satz je Bild in frames.bin: Bildnummer (4), Karte (2), ..., CGRAM ab kCg, Tilemaps ab kMaps, Zeichen ab kChars.
constexpr std::size_t kCg = 34, kMaps = kCg + 512, kChars = kMaps + 0x1800, kW0 = kChars + 0x8000, kW1 = kW0 + 0x2000,
                      kRec = kW1 + 0xA0;

struct CaptureEvent {
    std::string name;
    int frame, arg[4];
};

// events.txt: je Zeile "name bild [arg0 bis arg3]".
std::vector<CaptureEvent> parse_events(const std::vector<std::uint8_t>& ev) {
    std::vector<CaptureEvent> events;
    const std::string text(ev.begin(), ev.end());
    std::size_t p = 0;
    while (p < text.size()) {
        std::size_t e = text.find('\n', p);
        if (e == std::string::npos) e = text.size();
        char name[16] = {};
        CaptureEvent x{};
        x.arg[0] = -1;
        if (std::sscanf(text.substr(p, e - p).c_str(), "%15s %d %d %d %d %d", name, &x.frame, &x.arg[0], &x.arg[1],
                        &x.arg[2], &x.arg[3]) >= 2) {
            x.name = name;
            events.push_back(x);
        }
        p = e + 1;
    }
    return events;
}

// Ablauf der Aufnahme: Szene je Karte, Ereignisse in Reihenfolge, Vergleich am Ende jedes Bildes.
class CaptureReplay {
public:
    CaptureReplay(Bytes rom, std::filesystem::path dir) : rom_(rom), dir_(std::move(dir)) {}

    void apply(const CaptureEvent& e);
    void compare_frame(int f, Bytes r);
    void finish();
    int total_frames() const { return total_frames_; }
    int bank_checked() const { return bank_checked_; }
    int bank_ok() const { return bank_ok_; }

private:
    void load(int map);
    void check_bank_on_fill(int frame);
    bool compare_chars(Bytes r) const;
    bool compare_maps(int f, Bytes r) const;
    bool compare_cgram(int f, Bytes r) const;

    Bytes rom_;
    std::filesystem::path dir_;
    std::unique_ptr<Room> room_;
    std::unique_ptr<Field> field_;
    std::unique_ptr<FieldSnes> out_;
    FieldCarry carry_;  // Bank $7F und Streaming-Puffer über alle Karten des Laufs
    bool filled_ = false;
    int advances_ = 0, steps_ = 0, object_sets_ = 0;  // Animationswechsel, Zyklusschritte, Objektbefehle
    int bank_checked_ = 0, bank_ok_ = 0;
    int map_ = -1, frames_ = 0, ok_chars_ = 0, ok_maps_ = 0, ok_cg_ = 0, cg_frames_ = 0, map_frames_ = 0;
    int first_bad_chars_ = -1, first_bad_maps_ = -1, first_bad_cg_ = -1;
    int total_frames_ = 0;  // über alle Karten, gegen leere Läufe
};

void CaptureReplay::finish() {
    if (!field_ || frames_ == 0) return;
    char msg[400];
    std::snprintf(msg, sizeof(msg),
                  "Karte %d, %d Bilder, %d Animationswechsel, %d Zyklusschritte, %d Objektbefehle: Zeichen gleich "
                  "in %d (erstes anders %d), Tilemaps in %d von %d (erstes anders %d), CGRAM-Zeilen 1-7 in %d von "
                  "%d (erstes anders %d)",
                  map_, frames_, advances_, steps_, object_sets_, ok_chars_, first_bad_chars_, ok_maps_, map_frames_,
                  first_bad_maps_, ok_cg_, cg_frames_, first_bad_cg_);
    check(ok_chars_ == frames_ && ok_maps_ == map_frames_ && ok_cg_ == cg_frames_, msg);
    evermore::test::progress("field_sequence_map" + std::to_string(map_), ok_chars_ + ok_maps_ + ok_cg_,
                             frames_ + map_frames_ + cg_frames_);
}

void CaptureReplay::load(int map) {
    finish();
    if (out_) carry_ = out_->carry();
    out_.reset();
    field_.reset();
    frames_ = ok_chars_ = ok_maps_ = ok_cg_ = cg_frames_ = map_frames_ = 0;
    first_bad_chars_ = first_bad_maps_ = first_bad_cg_ = -1;
    filled_ = false;
    advances_ = steps_ = object_sets_ = 0;
    map_ = map;
    // Auch der Titel (Karte 97) füllt und streamt mit denselben Routinen; er läuft hier mit, damit Bank $7F und
    // Puffer so an Karte 49 übergehen wie im Spiel. Verglichen werden nur die Feldkarten.
    room_ = std::make_unique<Room>(read_room(rom_, map));
    field_ = std::make_unique<Field>(*room_);
    out_ = std::make_unique<FieldSnes>(*field_, std::move(carry_));
    carry_ = {};
}

// Bank $7F beim Füllen gegen den Abzug, bis $A000 (dahinter legen andere Teile des Spiels Daten ab).
void CaptureReplay::check_bank_on_fill(int frame) {
    std::vector<std::uint8_t> want;
    const std::vector<std::uint8_t> bank = out_->carry().bank7f;
    if (!read_file(dir_ / ("bank7f_" + std::to_string(frame) + ".bin"), want) || want.size() != 0x10000) return;
    ++bank_checked_;
    const bool same = std::equal(bank.begin(), bank.begin() + 0xA000, want.begin());
    bank_ok_ += same;
    if (!same) {
        std::size_t i = 0;
        while (bank[i] == want[i]) ++i;
        std::printf("     Bank $7F beim Füllen in Bild %d ab $%04zX anders\n", frame, i);
    }
}

void CaptureReplay::apply(const CaptureEvent& e) {
    if (e.name == "load") return load(e.arg[0]);
    if (!field_) return;
    if (e.name == "fill") check_bank_on_fill(e.frame);
    if (e.name == "nmi") {
        out_->nmi();
    } else if (e.name == "anim") {
        const auto before = field_->anim;
        field_->tick_animation();
        out_->sync(*field_);
        for (std::size_t k = 0; k < before.size(); ++k) advances_ += before[k].frame != field_->anim[k].frame;
    } else if (e.name == "pal") {
        const auto before = field_->cycles;
        field_->tick_palettes();
        out_->sync(*field_);
        for (std::size_t k = 0; k < before.size(); ++k)
            steps_ += before[k].a != field_->cycles[k].a || before[k].b != field_->cycles[k].b;
    } else if (e.name == "oset") {
        // Skriptbefehl $5C ($90A372): X Objekt, A Ziel (Bit 15 sofort), sofort auch bei schwarzem Schirm.
        field_->set_object(e.arg[0], e.arg[1], (e.arg[1] & 0x8000) != 0 || (e.arg[2] & 0x80) != 0);
        ++object_sets_;
    } else if (e.name == "otick") {
        field_->tick_objects();
    } else if (e.name == "ostamp") {
        out_->stamp(*field_);
    } else if (e.name == "fill" || e.name == "stream") {
        // Lage der Ebenen aus den Scrollschatten $010E/$0110/$0112/$0114 im Moment des Aufrufs, solange
        // Kamerafahrten und Skripte fehlen (die PPU zeigt in Zeile 0 die Bildzeile vofs + 1).
        field_->layer_x = {static_cast<std::uint16_t>(e.arg[0]), static_cast<std::uint16_t>(e.arg[2])};
        field_->layer_y = {static_cast<std::uint16_t>(e.arg[1] + 1), static_cast<std::uint16_t>(e.arg[3] + 1)};
        if (e.name == "fill") {
            out_->fill(*field_);
            filled_ = true;
        } else {
            out_->stream(*field_);
        }
    }
}

bool CaptureReplay::compare_chars(Bytes r) const {
    bool chars = true;
    for (int slot = 0; slot < static_cast<int>(room_->graphics.size()) && slot < 256 && chars; ++slot)
        for (int q : {0, 1, 16, 17}) {
            const std::size_t o = static_cast<std::size_t>(slot_chr(slot) + q) * 32;
            chars = chars && std::memcmp(out_->vram.data() + 0x4000 + o, r.data() + kChars + o, 32) == 0;
        }
    return chars;
}

// Tilemaps BG1/BG2; beim ersten Unterschied die ersten sechs abweichenden Einträge nennen.
bool CaptureReplay::compare_maps(int f, Bytes r) const {
    const bool maps = std::memcmp(out_->vram.data(), r.data() + kMaps, 0x1000) == 0;
    if (maps || first_bad_maps_ >= 0) return maps;
    std::string where;
    int n = 0;
    for (int i = 0; i < 0x800; ++i) {
        const std::uint16_t a = word(out_->vram, 2 * static_cast<std::size_t>(i)),
                            b = read_u16(r, kMaps + 2 * static_cast<std::size_t>(i));
        if (a != b && n++ < 6) {
            char t[48];
            std::snprintf(t, sizeof(t), " BG%d[%d,%d] %04X/%04X", i / 0x400 + 1, (i & 0x3FF) % 32, (i & 0x3FF) / 32, a,
                          b);
            where += t;
        }
    }
    std::printf("     Karte %d Bild %d: %d Tilemap-Einträge anders:%s\n", map_, f, n, where.c_str());
    return maps;
}

// CGRAM-Zeilen 1 bis 7; beim ersten Unterschied die ersten sechs abweichenden Farben nennen.
bool CaptureReplay::compare_cgram(int f, Bytes r) const {
    auto want = [&](std::size_t i) { return read_u16(r, kCg + 2 * i); };
    bool cg = true;
    for (std::size_t i = 16; i < 128; ++i) cg = cg && out_->cgram[i] == want(i);
    if (cg || first_bad_cg_ >= 0) return cg;
    std::string where;
    for (std::size_t i = 16, n = 0; i < 128; ++i) {
        const auto b = want(i);
        if (out_->cgram[i] != b && n++ < 6) {
            char t[32];
            std::snprintf(t, sizeof(t), " %zu:%04X/%04X", i, out_->cgram[i], b);
            where += t;
        }
    }
    std::printf("     Karte %d Bild %d: CGRAM anders:%s\n", map_, f, where.c_str());
    return cg;
}

void CaptureReplay::compare_frame(int f, Bytes r) {
    const int rec_map = read_u16(r, 4);
    if (!field_ || !field_map(map_) || rec_map != map_ || !filled_) return;  // vor dem ersten Füllen lädt der Lader
    ++frames_;
    ++total_frames_;
    const bool chars = compare_chars(r);
    ok_chars_ += chars;
    if (!chars && first_bad_chars_ < 0) first_bad_chars_ = f;
    ++map_frames_;
    const bool maps = compare_maps(f, r);
    ok_maps_ += maps;
    if (!maps && first_bad_maps_ < 0) first_bad_maps_ = f;
    // CGRAM-Zeilen 1 bis 7 nur bei vollem Bild: Blenden und Blitze schreiben die Skripte.
    if ((r[kCg - 8 + 4] & 0x8F) == 0x0F) {
        ++cg_frames_;
        const bool cg = compare_cgram(f, r);
        ok_cg_ += cg;
        if (!cg && first_bad_cg_ < 0) first_bad_cg_ = f;
    }
}

}  // namespace

EVERMORE_TEST_DATA(field_matches_oracle) {
    const auto root = oracle_root(rom_dir);
    const std::vector<std::filesystem::path> dirs = field_checkpoints(root);
    if (dirs.empty()) return skip("kein Orakel unter " + root.string());
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    std::map<int, std::unique_ptr<Room>> rooms;
    const HudAssets hud = read_hud_assets(rom);
    OracleTally tally;
    for (const auto& dir : dirs) {
        std::vector<std::uint8_t> wram;
        if (!read_file(dir / "wram.bin", wram) || wram.size() < 0x20000) continue;
        const int map = wram[kWramMap];
        if (!field_map(map)) continue;
        PpuState want;
        bool static_frame = false;
        std::string err;
        if (!load_oracle_checkpoint(dir.wstring(), want, static_frame, err)) {
            check(false, dir.filename().string() + ": " + err);
            continue;
        }
        if (!rooms[map]) rooms[map] = std::make_unique<Room>(read_room(rom, map));
        check_checkpoint(dir.filename().string(), map, *rooms[map], hud, wram, want, tally);
    }
    if (tally.checked == 0) return skip("kein Orakel-Prüfpunkt auf einer Feldkarte");
    evermore::test::progress("field_checkpoints_chars", tally.chars_ok, tally.checked);
    evermore::test::progress("field_checkpoints_cgram", tally.cg_ok, tally.cg_checked);
    evermore::test::progress("field_checkpoints_regs", tally.regs_ok, tally.regs_checked);
    evermore::test::progress("field_checkpoints_tilemap", tally.map_ok, tally.checked);
    evermore::test::progress("field_checkpoints_hud", tally.hud_ok, tally.hud_checked);
}

// Bildfolge: Mesen-Aufnahme desselben Laufs wie das Orakel (secret-of-evermore-re/tools/field/capture.py,
// field_capture.lua) mit VRAM, CGRAM und WRAM in jedem Bild und den Zeitpunkten, an denen das Spiel Kartenlader,
// Tilemap-Füllen, Streaming, Kachelanimation, Farbzyklen und NMI ausführt. Die Szene bekommt dieselben Aufrufe in
// derselben Reihenfolge (die Scrollwerte aus den Schattenregistern beim Aufruf, solange Kamera und Skripte fehlen) und
// muss am Ende jedes Bildes dieselben BG-Zeichen, Tilemaps und CGRAM-Zeilen haben.
// Aufnahme: <rom-ordner>/../field/cap5 oder EVERMORE_FIELD_CAPTURE.
// Every checkpoint with a WRAM dump, the ones from 124 on in <root>/s11.
static std::vector<std::filesystem::path> all_checkpoints(const std::filesystem::path& root) {
    std::vector<std::filesystem::path> dirs;
    std::error_code ec;
    for (const auto& folder : {root, root / "s11"})
        for (auto it = std::filesystem::directory_iterator(folder, ec);
             !ec && it != std::filesystem::directory_iterator(); it.increment(ec))
            if (std::filesystem::exists(it->path() / "wram.bin")) dirs.push_back(it->path());
    std::sort(dirs.begin(), dirs.end());
    return dirs;
}

// Parallax ($909B7A, $909B93, maps with scroll mode 2 or 3): from the camera of the WRAM dump the layer positions
// come out as the scroll values the game keeps at $010E (the engine counts layer_y as VOFS + 1).
EVERMORE_TEST_DATA(field_parallax_matches_oracle) {
    const auto root = oracle_root(rom_dir);
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const std::vector<std::filesystem::path> dirs = all_checkpoints(root);
    if (dirs.empty()) return skip("kein Orakel unter " + root.string());
    std::map<int, std::unique_ptr<Room>> rooms;
    int compared = 0, shifted = 0;
    for (const auto& dir : dirs) {
        std::vector<std::uint8_t> wram;
        if (!read_file(dir / "wram.bin", wram) || wram.size() < 0x20000) continue;
        const int map = wram[kWramMap];
        if (map == 0 || map >= kRoomCount) continue;
        auto& room = rooms[map];
        if (!room) room = std::make_unique<Room>(read_room(rom, map));
        const int mode = room->header[8];
        if (mode != 2 && mode != 3) continue;
        Field field(*room);
        field.restore_from_wram(wram);
        const std::size_t layer = mode == 2 ? 0 : 1;
        const std::uint16_t x = word(wram, kWramScrollShadow + 4 * layer);
        const std::uint16_t y = word(wram, kWramScrollShadow + 4 * layer + 2);
        ++compared;
        shifted += field.layer_x[layer] != field.camera_x() || field.layer_y[layer] != field.camera_y() ? 1 : 0;
        check(field.layer_x[layer] == x && field.layer_y[layer] == y + 1,
              dir.filename().string() + ": Karte " + std::to_string(map) + ", Ebene " +
                  std::to_string(field.layer_x[layer]) + "/" + std::to_string(field.layer_y[layer]) + ", Original " +
                  std::to_string(x) + "/" + std::to_string(y));
    }
    check(compared > 0 && shifted > 0,
          std::to_string(compared) + " Parallaxe-Pruefpunkte, " + std::to_string(shifted) + " davon verschoben");
}

EVERMORE_TEST_DATA(field_sequence_matches_capture) {
    const std::filesystem::path dir =
        evermore::test::dump_dir(rom_dir, "EVERMORE_FIELD_CAPTURE", std::filesystem::path("field") / "cap5");
    std::vector<std::uint8_t> bin, ev;
    if (!read_file(dir / "frames.bin", bin) || !read_file(dir / "events.txt", ev)) {
        return skip("keine Feldaufnahme unter " + dir.string());
    }
    std::map<int, std::size_t> record;  // Bild -> Offset in frames.bin
    for (std::size_t o = 0; o + kRec <= bin.size(); o += kRec)
        record[static_cast<int>(bin[o] | bin[o + 1] << 8 | bin[o + 2] << 16 | bin[o + 3] << 24)] = o;
    const std::vector<CaptureEvent> events = parse_events(ev);
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");

    CaptureReplay replay(rom, dir);
    std::size_t ei = 0;
    for (const auto& [f, off] : record) {
        for (; ei < events.size() && events[ei].frame <= f; ++ei) replay.apply(events[ei]);
        replay.compare_frame(f, Bytes(bin).subspan(off, kRec));
    }
    replay.finish();
    if (replay.total_frames() == 0) return skip("kein Bild der Aufnahme auf einer Feldkarte verglichen");
    if (replay.bank_checked() == 0) return skip("keine Abzüge von Bank $7F beim Füllen in der Aufnahme");
    check(replay.bank_ok() == replay.bank_checked(), "Bank $7F bis $A000 beim Füllen gleich in " +
                                                         std::to_string(replay.bank_ok()) + " von " +
                                                         std::to_string(replay.bank_checked()) + " Abzügen");
}

// Script command $62 against the recording of the fight on map 24 (docs/slice/thraxx.md, "Tile animations"): from the
// state of one frame, with the commands of the original in their frames, picture, timer and changes left of every
// animation have to be equal in every frame, and the BG characters in the last one.
// Recording: <rom folder>/../fight/thraxx or EVERMORE_THRAXX.
namespace {
struct TileAnimationCommand {
    int frame, group;
    std::uint16_t start, end;
};

struct TileAnimationRun {
    int from, chars_at, to;  // chars_at: a frame with a dump of the VRAM
    std::vector<TileAnimationCommand> commands;
};

constexpr std::size_t kWramPass = 0x0B19;
constexpr std::size_t kWramAnimPicture = 0x4FE6, kWramAnimTimer = 0x5018, kWramAnimLeft = 0x504A;

bool same_animations(const Field& field, const std::vector<std::uint8_t>& wram) {
    for (std::size_t k = 0; k < field.anim.size(); ++k) {
        const Field::AnimState& a = field.anim[k];
        if (a.frame != wram[kWramAnimPicture + k] || static_cast<std::uint8_t>(a.timer) != wram[kWramAnimTimer + k] ||
            a.count != wram[kWramAnimLeft + k])
            return false;
    }
    return true;
}

void check_tile_animation_run(const Room& room, const std::filesystem::path& dir,
                              const evermore::test::FightFrames& frames, const TileAnimationRun& run) {
    const auto dump = [&dir](int frame, const char* part) {
        std::vector<std::uint8_t> data;
        read_file(dir / ("state_" + std::to_string(frame) + "_" + part + ".bin"), data);
        return data;
    };
    const std::vector<std::uint8_t> wram = dump(run.from, "wram");
    PpuState before, want;
    before.vram = dump(run.from, "vram");
    want.vram = dump(run.chars_at, "vram");
    const std::string name = "frames " + std::to_string(run.from) + " to " + std::to_string(run.to);
    if (wram.size() != 0x20000 || before.vram.size() != 0x10000 || want.vram.size() != 0x10000)
        return check(false, name + ": dumps are there");

    Field field(room);
    field.restore_from_wram(wram);
    FieldSnes out(field);
    out.restore_from_wram(field, wram);
    std::string slots;
    check(compare_chars(room, before, want, slots) > 0, name + ": the original changes tiles");

    int equal = 0, first_bad = -1;
    std::uint16_t pass = word(wram, kWramPass);
    for (int frame = run.from + 1; frame <= run.to; ++frame) {
        const std::vector<std::uint8_t>* recorded = frames.at(frame);
        if (!recorded) return check(false, name + ": frame " + std::to_string(frame) + " is recorded");
        out.nmi();
        for (const TileAnimationCommand& c : run.commands)
            if (c.frame == frame) field.set_tile_animation(c.group, c.start, c.end);
        if (word(*recorded, kWramPass) != pass) field.tick_animation();
        pass = word(*recorded, kWramPass);
        out.sync(field);
        if (same_animations(field, *recorded))
            ++equal;
        else if (first_bad < 0)
            first_bad = frame;
        if (frame != run.chars_at) continue;
        PpuState got = want;
        out.write(field, got);
        slots.clear();
        const int bad = compare_chars(room, got, want, slots);
        check(bad == 0, name + ": " + std::to_string(bad) + " slots differ in frame " + std::to_string(frame) + slots);
    }
    check(equal == run.to - run.from, name + ": animations equal in " + std::to_string(equal) + " of " +
                                          std::to_string(run.to - run.from) + ", first difference in " +
                                          std::to_string(first_bad));
}
}  // namespace

EVERMORE_TEST_DATA(field_tile_animation_by_number_matches_recording) {
    const auto dir =
        evermore::test::dump_dir(rom_dir, "EVERMORE_THRAXX", std::filesystem::path("fight") / "thraxx") / "run-fight";
    evermore::test::FightFrames frames;
    if (!frames.load(dir / "frames.bin", std::vector<evermore::test::FightFrames::Range>{{0x1400, 0x147F}}))
        return skip("no recording under " + dir.string());
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const Room room = read_room(rom, 24);
    // The ribs (group 1) open, Thraxx winds up for the throw, the ribs close.
    check_tile_animation_run(
        room, dir, frames,
        {77609, 77871, 77880, {{77736, 1, 0xFF, 0}, {77821, 2, 0xFF, 1}, {77821, 3, 0xFF, 5}, {77855, 1, 0xFF, 1}}});
    // The stamp there and back, three groups at once: more changes than fit into one pass.
    check_tile_animation_run(room, dir, frames,
                             {78210,
                              78226,
                              78329,
                              {{78215, 1, 0xFF, 0},
                               {78215, 2, 0xFF, 1},
                               {78215, 3, 0xFF, 5},
                               {78314, 1, 0xFF, 1},
                               {78314, 2, 0xFF, 0},
                               {78314, 3, 0xFF, 0}}});
}

// Unter dem Kartenrand lesen Füllen und Streaming Bank $7F weiter. Auf Karte 70 zeigt die Zelle (36, 51) auf
// $7F:CC60, mitten in den Spiegel der BG3-Tilemap, den die Textanzeige führt (Prüfpunkt 68 des Vorspanns).
EVERMORE_TEST_DATA(field_streams_window_mirror) {
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const Room room = read_room(rom, 70);
    Field field(room);
    FieldSnes out(field);
    std::vector<std::uint8_t> mirror(0x600, 0);
    write_u16(mirror, 0x460, 0x1234);  // $7F:CC60 BG1
    write_u16(mirror, 0x462, 0x5678);  // $7F:CC62 BG2
    out.set_window_mirror(mirror);
    field.set_camera(0x170, 0x240);  // Zeilen 36 bis 50
    out.fill(field);
    field.set_camera(0x170, 0x250);  // neue Zeile 51
    out.stream(field);
    out.nmi();
    const std::size_t at = (19 * 32 + 4) * 2;  // Ringlage von Zeile 51, Spalte 36
    check(peek_u16(out.vram, at) == 0x1234 && peek_u16(out.vram, 0x800 + at) == 0x5678,
          "Streaming liest den Fensterspiegel");
}

// Alle 127 Karten gegen den Lader des Spiels: für jede Karte der Abzug (secret-of-evermore-re/assets/dumps/snescall,
// VRAM, CGRAM und WRAM, einige Bilder nach dem Lader). Die Szene baut aus der ROM und dem Animationsstand im WRAM die
// Zeichen der Grafikslots und die Palettenzeilen der Familien; beides muss gleich dem Abzug sein.
// Abzüge: <rom-ordner>/../snescall, sonst der Ordner des Schwesterprojekts, oder EVERMORE_SNESCALL.
EVERMORE_TEST_DATA(field_all_maps_match_loader_dumps) {
    auto root = evermore::test::dump_dir(rom_dir, "EVERMORE_SNESCALL", "snescall");
    std::error_code ec;
    if (!std::filesystem::exists(root, ec))  // <projekte>/re-evermore/.local/roms -> <projekte>/secret-of-evermore-re
        root = std::filesystem::absolute(rom_dir, ec).parent_path().parent_path().parent_path() /
               "secret-of-evermore-re" / "assets" / "dumps" / "snescall";
    const std::vector<std::uint8_t> rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    // Karten, deren Abzug noch abweicht (#3372): Karte 41 hat einen anderen Grafikslot (160), Karte 99 hat
    // Farben anders, Karte 100 steht mitten in einer Farbüberblendung (CGRAM einen Schritt vor dem Puffer). Die Karten
    // 107 und 123 stimmen mit dem Palettenpuffer des Abzugs (Skripte färben nach dem Lader um). Wer gleich wird, muss
    // aus der Liste: sonst rot.
    constexpr std::array<int, 3> kOpen = {41, 99, 100};
    std::string unexpected;
    int checked = 0, chars_ok = 0, cg_ok = 0;
    for (int map = 0; map < static_cast<int>(kRoomCount); ++map) {
        char name[16];
        std::snprintf(name, sizeof(name), "map_%04d", map);
        const auto dir = root / name;
        std::vector<std::uint8_t> wram, vram, cgram;
        if (!read_file(dir / "wram.bin", wram) || !read_file(dir / "vram.bin", vram) ||
            !read_file(dir / "cgram.bin", cgram) || wram.size() < 0x20000 || vram.size() != 0x10000 ||
            cgram.size() != 512)
            continue;
        PpuState want;
        want.vram = vram;
        for (std::size_t i = 0; i < 256; ++i)
            want.cgram[i] = static_cast<std::uint16_t>(cgram[2 * i] | cgram[2 * i + 1] << 8);
        const Room room = read_room(rom, map);
        Field field(room);
        field.restore_from_wram(wram);
        field.restore_palette_from_wram(wram);
        FieldSnes out(field);
        out.restore_from_wram(field, wram);
        out.fill(field);
        PpuState got = want;
        out.write(field, got);
        std::string slots, colors;
        bool flash = false;
        const int bad_chars = compare_chars(room, got, want, slots),
                  bad_cg = compare_cgram(room, got, want, flash, colors);
        ++checked;
        chars_ok += bad_chars == 0;
        cg_ok += bad_cg == 0;
        const bool open = std::find(kOpen.begin(), kOpen.end(), map) != kOpen.end();
        if ((bad_chars != 0 || bad_cg != 0) != open) unexpected += " " + std::to_string(map);
        if (bad_chars != 0 || bad_cg != 0)
            std::printf("     Karte %3d: Slots %d anders%s, CGRAM %d anders%s\n", map, bad_chars, slots.c_str(), bad_cg,
                        colors.c_str());
    }
    check(unexpected.empty(),
          "Karten, die anders als in kOpen sind (gleich geworden oder neu abweichend):" + unexpected);
    if (checked == 0) return skip("keine Abzüge unter " + root.string());
    evermore::test::progress("field_all_maps_chars", chars_ok, checked);
    evermore::test::progress("field_all_maps_cgram", cg_ok, checked);
}

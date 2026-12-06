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
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "check.h"
#include "gfx/ppu_dump.h"
#include "rom/rom_check.h"
#include "scene/field.h"
#include "scene/field_snes.h"
#include "world/room.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

std::filesystem::path oracle_root(const std::string& rom_dir) {
    char buf[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableA("EVERMORE_ORACLE", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return std::filesystem::path(buf);
    return std::filesystem::path(rom_dir).parent_path() / "oracle";
}

bool read_all(const std::filesystem::path& p, std::vector<std::uint8_t>& out) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, p.wstring().c_str(), L"rb") != 0 || !f) return false;
    std::fseek(f, 0, SEEK_END);
    const long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? static_cast<std::size_t>(n) : 0);
    const bool ok = out.empty() || std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

std::uint16_t word(const std::vector<std::uint8_t>& v, std::size_t byte) {
    return static_cast<std::uint16_t>(v[byte] | v[byte + 1] << 8);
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

}  // namespace

EVERMORE_TEST_DATA(field_matches_oracle) {
    const auto root = oracle_root(rom_dir);
    std::vector<std::filesystem::path> dirs;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec))
        if (it->is_directory() && std::filesystem::exists(it->path() / "wram.bin") &&
            checkpoint_number(it->path()) <= kFieldCheckpointsUpTo)
            dirs.push_back(it->path());
    std::sort(dirs.begin(), dirs.end());
    if (dirs.empty()) {
        return skip("kein Orakel unter " + root.string());
    }
    std::vector<std::uint8_t> rom;
    const std::string rom_path = rom_dir + "/Secret of Evermore (Europe).sfc";
    load_rom(std::wstring(rom_path.begin(), rom_path.end()), rom);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    std::map<int, std::unique_ptr<Room>> rooms;
    const HudAssets hud = read_hud_assets(rom);
    int hud_checked = 0, hud_ok = 0;
    int checked = 0, chars_ok = 0, cg_ok = 0, cg_checked = 0, regs_ok = 0, regs_checked = 0, map_ok = 0;
    for (const auto& dir : dirs) {
        std::vector<std::uint8_t> wram;
        if (!read_all(dir / "wram.bin", wram) || wram.size() < 0x20000) continue;
        const int map = wram[0x0ADB];
        if (!field_map(map)) continue;
        PpuState want;
        bool static_frame = false;
        std::string err;
        if (!load_oracle_checkpoint(dir.wstring(), want, static_frame, err)) {
            check(false, dir.filename().string() + ": " + err);
            continue;
        }
        if (!rooms[map]) rooms[map] = std::make_unique<Room>(read_room(rom, map));
        const Room& room = *rooms[map];
        Field field(room);
        field.restore_from_wram(wram);
        FieldSnes out(field);
        out.set_hud_assets(hud);
        out.restore_from_wram(field, wram);
        // Tilemap-Fenster: frisch gefüllt, Bank $7F aus dem Abzug. Das VRAM am Bildende hat das Streaming des
        // Vorbilds (DMA im NMI), also die Scrollwerte vom Bildanfang: die Register des Orakels (10 Bit), auf die
        // Kartenkoordinate der Schatten ergänzt.
        Field moved(room);
        moved.restore_from_wram(wram);
        auto full = [](std::uint16_t shadow, std::uint16_t reg) {
            const int delta = ((reg - (shadow & 0x3FF) + 0x200) & 0x3FF) - 0x200;
            return static_cast<std::uint16_t>(shadow + delta);
        };
        for (int l = 0; l < 2; ++l) {
            const auto li = static_cast<std::size_t>(l);
            moved.layer_x[li] = full(word(wram, 0x010E + 4 * li), want.regs.hofs[li]);
            moved.layer_y[li] = static_cast<std::uint16_t>(full(word(wram, 0x0110 + 4 * li), want.regs.vofs[li]) + 1);
        }
        FieldSnes fresh(moved);
        fresh.restore_from_wram(moved, wram);
        fresh.fill(moved);
        // HUD: an, wenn $0B29 Bit 0 gesetzt ist ($CF9139); Lage, Lebenspunkte und Stufe des Jungen (Figur $4E89)
        // aus dem WRAM; den Höchstwert liest $CF91B1 über den Zeiger bei Figur+$60 (Werteblock im WRAM) an +$0F.
        const bool hud_on = (wram[0x0B29] & 1) != 0;
        if (hud_on)
            field.hud = {true, word(wram, 0x051D), word(wram, 0x051F), word(wram, 0x4E89 + 0x2A),
                         word(wram, (word(wram, 0x4E89 + 0x60) + 0x0F) & 0x1FFF)};
        PpuState got = want;
        out.write(field, got);
        const std::string name = dir.filename().string();
        ++checked;

        // Zeichen: nur die Grafikslots des Raums (dahinter legen Vorspann-Texte und Figuren eigene Grafik ab).
        int bad_chars = 0;
        std::string slots;
        for (int slot = 0; slot < static_cast<int>(room.graphics.size()) && slot < 256; ++slot) {
            const int c = slot_chr(slot);
            bool same = true;
            for (int q : {0, 1, 16, 17}) {
                const std::size_t o = 0x4000 + static_cast<std::size_t>(c + q) * 32;
                same = same && std::equal(got.vram.begin() + static_cast<std::ptrdiff_t>(o),
                                          got.vram.begin() + static_cast<std::ptrdiff_t>(o + 32),
                                          want.vram.begin() + static_cast<std::ptrdiff_t>(o));
            }
            if (!same && bad_chars++ < 8) slots += " " + std::to_string(slot);
        }
        // CGRAM: die Zeilen der Palettenfamilien der Karte. Weiße Blitze (alle Farben $7FFF) schreibt das Skript
        // direkt in die CGRAM, Zeilen ohne Familie belegt der Vorspann selbst; beides gehört nicht zur Kartenszene.
        int bad_cg = 0;
        std::string colors;
        const std::size_t cg_end = 16 * (1 + std::min<std::size_t>(room.families.size(), 7));
        const bool flash =
            std::all_of(want.cgram.begin() + 17, want.cgram.begin() + 32, [](std::uint16_t c) { return c == 0x7FFF; });
        if (flash) colors = " (weißer Blitz, Skript)";
        for (std::size_t i = 16; i < cg_end && !flash; ++i)
            if (got.cgram[i] != want.cgram[i] && bad_cg++ < 4) {
                char t[32];
                std::snprintf(t, sizeof(t), " %zu:%04X/%04X", i, got.cgram[i], want.cgram[i]);
                colors += t;
            }
        // Register: feste BG-Register gegen das Orakel; die Scrollwerte aus der Kamera gegen die Schattenregister
        // im selben WRAM ($010E/$0110/$0112/$0114), denn das Orakel zeigt die Werte vom Bildanfang, das WRAM den
        // Stand am Bildende (bei fahrender Kamera ein Bild weiter).
        const PpuRegs &g = got.regs, &w = want.regs;
        auto vofs = [&](std::size_t l) { return static_cast<std::uint16_t>(field.layer_y[l] - 1); };
        const bool scroll = field.layer_x[0] == word(wram, 0x010E) && vofs(0) == word(wram, 0x0110) &&
                            field.layer_x[1] == word(wram, 0x0112) && vofs(1) == word(wram, 0x0114);
        const bool regs = g.bgmode == w.bgmode && g.bgsc[0] == w.bgsc[0] && g.bgsc[1] == w.bgsc[1] &&
                          g.bg12nba == w.bg12nba && scroll;
        // Kopfbytes für Hauptschirm, Unterschirm und Farbmathematik; BG3 (HUD, Textfenster) setzt nicht die Karte.
        char head[96];
        std::snprintf(head, sizeof(head), " TM %02X/%02X TS %02X/%02X CGWSEL %02X/%02X CGADSUB %02X/%02X", g.tm, w.tm,
                      g.ts, w.ts, g.cgwsel, w.cgwsel, g.cgadsub, w.cgadsub);
        // Texttafeln des Vorspanns (nur BG3 auf dem Hauptschirm) stellt das Skript selbst ein.
        const bool card = w.tm == 0x04;
        const bool header = card || ((g.tm & ~4) == (w.tm & ~4) && (g.ts & ~4) == (w.ts & ~4) && g.cgwsel == w.cgwsel &&
                                     g.cgadsub == w.cgadsub);
        if (card) std::snprintf(head, sizeof(head), " Texttafel (nur BG3, Skript)");
        int bad_map = 0, cells = 0;
        for (int layer = 0; layer < 2; ++layer)
            for (int r = 0; r < 15; ++r)
                for (int c = 0; c < 17; ++c) {
                    const int idx = (((fresh.stream_row[layer] + r) & 31) << 5) | ((fresh.stream_col[layer] + c) & 31);
                    const std::size_t o = static_cast<std::size_t>(layer * 0x800 + idx * 2);
                    ++cells;
                    bad_map += word(fresh.vram, o) != word(want.vram, o) ? 1 : 0;
                }
        chars_ok += bad_chars == 0;
        cg_ok += !flash && bad_cg == 0;
        cg_checked += !flash;
        regs_ok += regs && header && !card;
        regs_checked += !card;
        map_ok += bad_map == 0;
        char msg[600];
        std::snprintf(msg, sizeof(msg),
                      "%s Karte %d: Slots %d anders%s, CGRAM %d Farben anders%s, Register %s (hofs %u/%u vofs %u/%u, "
                      "Schatten %u/%u %u/%u),%s Kopf %s, Tilemap-Fenster %d von %d anders",
                      name.c_str(), map, bad_chars, slots.empty() ? "" : (" (" + slots + ")").c_str(), bad_cg,
                      colors.c_str(), regs ? "gleich" : "anders", field.layer_x[0], field.layer_x[1], vofs(0), vofs(1),
                      word(wram, 0x010E), word(wram, 0x0112), word(wram, 0x0110), word(wram, 0x0114), head,
                      header ? "gleich" : "anders", bad_map, cells);
        check(bad_chars == 0 && bad_cg == 0 && regs && header && bad_map == 0, msg);
        if (hud_on) {
            // Kasten (3 x 10 Einträge), HUD-Zeichen, CGRAM 8-15, BG3-Register und BG3 auf dem Hauptschirm.
            int bad = 0;
            const int col = word(wram, 0x051D), row = word(wram, 0x051F);
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 10; ++c) {
                    const std::size_t o =
                        0x1000 + 2 * static_cast<std::size_t>(((row + r) & 31) * 32 + ((col + c) & 31));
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
                    name.c_str(), cells_bad, chars_same ? "gleich" : "anders", colors_bad, bg3 ? "gleich" : "anders",
                    g.bgsc[2], w.bgsc[2], g.bg34nba, w.bg34nba, g.hofs[2], w.hofs[2], g.vofs[2], w.vofs[2]);
            ++hud_checked;
            hud_ok += bad == 0;
            check(bad == 0, name + ": HUD " + std::to_string(bad) + " Abweichungen (Kasten, Zeichen, CGRAM 8-15, BG3)");
        }
    }
    if (checked == 0) return skip("kein Orakel-Prüfpunkt auf einer Feldkarte");
    evermore::test::progress("field_checkpoints_chars", chars_ok, checked);
    evermore::test::progress("field_checkpoints_cgram", cg_ok, cg_checked);
    evermore::test::progress("field_checkpoints_regs", regs_ok, regs_checked);
    evermore::test::progress("field_checkpoints_tilemap", map_ok, checked);
    evermore::test::progress("field_checkpoints_hud", hud_ok, hud_checked);
}

// Bildfolge: Mesen-Aufnahme desselben Laufs wie das Orakel (secret-of-evermore-re/tools/field/capture.py,
// field_capture.lua) mit VRAM, CGRAM und WRAM in jedem Bild und den Zeitpunkten, an denen das Spiel Kartenlader,
// Tilemap-Füllen, Streaming, Kachelanimation, Farbzyklen und NMI ausführt. Die Szene bekommt dieselben Aufrufe in
// derselben Reihenfolge (die Scrollwerte aus den Schattenregistern beim Aufruf, solange Kamera und Skripte fehlen) und
// muss am Ende jedes Bildes dieselben BG-Zeichen, Tilemaps und CGRAM-Zeilen haben.
// Aufnahme: <rom-ordner>/../field/cap5 oder EVERMORE_FIELD_CAPTURE.
EVERMORE_TEST_DATA(field_sequence_matches_capture) {
    std::filesystem::path dir;
    {
        char buf[MAX_PATH] = {};
        const DWORD n = GetEnvironmentVariableA("EVERMORE_FIELD_CAPTURE", buf, MAX_PATH);
        dir = n > 0 && n < MAX_PATH ? std::filesystem::path(buf)
                                    : std::filesystem::path(rom_dir).parent_path() / "field" / "cap5";
    }
    std::vector<std::uint8_t> bin, ev;
    if (!read_all(dir / "frames.bin", bin) || !read_all(dir / "events.txt", ev)) {
        return skip("keine Feldaufnahme unter " + dir.string());
    }
    constexpr std::size_t kCg = 34, kMaps = kCg + 512, kChars = kMaps + 0x1800, kW0 = kChars + 0x8000,
                          kW1 = kW0 + 0x2000, kRec = kW1 + 0xA0;
    std::map<int, std::size_t> record;  // Bild -> Offset in frames.bin
    int total_frames = 0;               // über alle Karten, gegen leere Läufe
    for (std::size_t o = 0; o + kRec <= bin.size(); o += kRec)
        record[static_cast<int>(bin[o] | bin[o + 1] << 8 | bin[o + 2] << 16 | bin[o + 3] << 24)] = o;
    struct Event {
        std::string name;
        int frame, arg[4];
    };
    std::vector<Event> events;
    {
        std::string text(ev.begin(), ev.end());
        std::size_t p = 0;
        while (p < text.size()) {
            std::size_t e = text.find('\n', p);
            if (e == std::string::npos) e = text.size();
            char name[16] = {};
            Event x{};
            x.arg[0] = -1;
            if (std::sscanf(text.substr(p, e - p).c_str(), "%15s %d %d %d %d %d", name, &x.frame, &x.arg[0], &x.arg[1],
                            &x.arg[2], &x.arg[3]) >= 2) {
                x.name = name;
                events.push_back(x);
            }
            p = e + 1;
        }
    }
    std::vector<std::uint8_t> rom;
    const std::string rom_path = rom_dir + "/Secret of Evermore (Europe).sfc";
    load_rom(std::wstring(rom_path.begin(), rom_path.end()), rom);
    if (rom.empty()) return check(false, "Europa-ROM geladen");

    std::unique_ptr<Room> room;
    std::unique_ptr<Field> field;
    std::unique_ptr<FieldSnes> out;
    FieldCarry carry;  // Bank $7F und Streaming-Puffer über alle Karten des Laufs
    bool filled = false;
    int advances = 0, steps = 0, object_sets = 0;  // Animationswechsel, Zyklusschritte, Objektbefehle
    int bank_checked = 0, bank_ok = 0;
    int map = -1, frames = 0, ok_chars = 0, ok_maps = 0, ok_cg = 0, cg_frames = 0, map_frames = 0;
    int first_bad_chars = -1, first_bad_maps = -1, first_bad_cg = -1;
    auto finish = [&]() {
        if (!field || frames == 0) return;
        char msg[400];
        std::snprintf(msg, sizeof(msg),
                      "Karte %d, %d Bilder, %d Animationswechsel, %d Zyklusschritte, %d Objektbefehle: Zeichen gleich "
                      "in %d (erstes anders %d), Tilemaps in %d von %d (erstes anders %d), CGRAM-Zeilen 1-7 in %d von "
                      "%d (erstes anders %d)",
                      map, frames, advances, steps, object_sets, ok_chars, first_bad_chars, ok_maps, map_frames,
                      first_bad_maps, ok_cg, cg_frames, first_bad_cg);
        check(ok_chars == frames && ok_maps == map_frames && ok_cg == cg_frames, msg);
        evermore::test::progress("field_sequence_map" + std::to_string(map), ok_chars + ok_maps + ok_cg,
                                 frames + map_frames + cg_frames);
    };
    std::size_t ei = 0;
    for (const auto& [f, off] : record) {
        const std::uint8_t* r = bin.data() + off;
        const int rec_map = r[4] | r[5] << 8;
        for (; ei < events.size() && events[ei].frame <= f; ++ei) {
            const Event& e = events[ei];
            if (e.name == "load") {
                finish();
                if (out) carry = out->carry();
                out.reset();
                field.reset();
                frames = ok_chars = ok_maps = ok_cg = cg_frames = map_frames = 0;
                first_bad_chars = first_bad_maps = first_bad_cg = -1;
                filled = false;
                advances = steps = object_sets = 0;
                map = e.arg[0];
                // Auch der Titel (Karte 97) füllt und streamt mit denselben Routinen; er läuft hier mit, damit Bank
                // $7F und Puffer so an Karte 49 übergehen wie im Spiel. Verglichen werden nur die Feldkarten.
                room = std::make_unique<Room>(read_room(rom, map));
                field = std::make_unique<Field>(*room);
                out = std::make_unique<FieldSnes>(*field, std::move(carry));
                carry = {};
                continue;
            }
            if (!field) continue;
            if (e.name == "fill") {
                // Bank $7F beim Füllen gegen den Abzug, bis $A000 (dahinter legen andere Teile des Spiels Daten ab)
                std::vector<std::uint8_t> want;
                const std::vector<std::uint8_t> bank = out->carry().bank7f;
                if (read_all(dir / ("bank7f_" + std::to_string(e.frame) + ".bin"), want) && want.size() == 0x10000) {
                    ++bank_checked;
                    const bool same = std::equal(bank.begin(), bank.begin() + 0xA000, want.begin());
                    bank_ok += same;
                    if (!same) {
                        std::size_t i = 0;
                        while (bank[i] == want[i]) ++i;
                        std::printf("     Bank $7F beim Füllen in Bild %d ab $%04zX anders\n", e.frame, i);
                    }
                }
            }
            if (e.name == "nmi") {
                out->nmi();
            } else if (e.name == "anim") {
                const auto before = field->anim;
                field->tick_animation();
                out->sync(*field);
                for (std::size_t k = 0; k < before.size(); ++k) advances += before[k].frame != field->anim[k].frame;
            } else if (e.name == "pal") {
                const auto before = field->cycles;
                field->tick_palettes();
                out->sync(*field);
                for (std::size_t k = 0; k < before.size(); ++k)
                    steps += before[k].a != field->cycles[k].a || before[k].b != field->cycles[k].b;
            } else if (e.name == "oset") {
                // Skriptbefehl $5C ($90A372): X Objekt, A Ziel (Bit 15 sofort), sofort auch bei schwarzem Schirm.
                field->set_object(e.arg[0], e.arg[1], (e.arg[1] & 0x8000) != 0 || (e.arg[2] & 0x80) != 0);
                ++object_sets;
            } else if (e.name == "otick") {
                field->tick_objects();
            } else if (e.name == "ostamp") {
                out->stamp(*field);
            } else if (e.name == "fill" || e.name == "stream") {
                // Lage der Ebenen aus den Scrollschatten $010E/$0110/$0112/$0114 im Moment des Aufrufs, solange
                // Kamerafahrten und Skripte fehlen (die PPU zeigt in Zeile 0 die Bildzeile vofs + 1).
                field->layer_x = {static_cast<std::uint16_t>(e.arg[0]), static_cast<std::uint16_t>(e.arg[2])};
                field->layer_y = {static_cast<std::uint16_t>(e.arg[1] + 1), static_cast<std::uint16_t>(e.arg[3] + 1)};
                if (e.name == "fill") {
                    out->fill(*field);
                    filled = true;
                } else {
                    out->stream(*field);
                }
            }
        }
        if (!field || !field_map(map) || rec_map != map || !filled)
            continue;  // vor dem ersten Füllen lädt der Lader noch
        ++frames;
        ++total_frames;
        bool chars = true;
        for (int slot = 0; slot < static_cast<int>(room->graphics.size()) && slot < 256 && chars; ++slot)
            for (int q : {0, 1, 16, 17}) {
                const std::size_t o = static_cast<std::size_t>(slot_chr(slot) + q) * 32;
                chars = chars && std::memcmp(out->vram.data() + 0x4000 + o, r + kChars + o, 32) == 0;
            }
        ok_chars += chars;
        if (!chars && first_bad_chars < 0) first_bad_chars = f;
        {
            ++map_frames;
            const bool maps = std::memcmp(out->vram.data(), r + kMaps, 0x1000) == 0;
            ok_maps += maps;
            if (!maps && first_bad_maps < 0) {
                first_bad_maps = f;
                std::string where;
                int n = 0;
                for (int i = 0; i < 0x800; ++i) {
                    const std::uint16_t a = word(out->vram, 2 * static_cast<std::size_t>(i)),
                                        b = static_cast<std::uint16_t>(r[kMaps + 2 * i] | r[kMaps + 2 * i + 1] << 8);
                    if (a != b && n++ < 6) {
                        char t[48];
                        std::snprintf(t, sizeof(t), " BG%d[%d,%d] %04X/%04X", i / 0x400 + 1, (i & 0x3FF) % 32,
                                      (i & 0x3FF) / 32, a, b);
                        where += t;
                    }
                }
                std::printf("     Karte %d Bild %d: %d Tilemap-Einträge anders:%s\n", map, f, n, where.c_str());
            }
        }
        // CGRAM-Zeilen 1 bis 7 nur bei vollem Bild: Blenden und Blitze schreiben die Skripte.
        if ((r[kCg - 8 + 4] & 0x8F) == 0x0F) {
            ++cg_frames;
            bool cg = true;
            for (std::size_t i = 16; i < 128; ++i)
                cg = cg && out->cgram[i] == static_cast<std::uint16_t>(r[kCg + 2 * i] | r[kCg + 2 * i + 1] << 8);
            ok_cg += cg;
            if (!cg && first_bad_cg < 0) {
                first_bad_cg = f;
                std::string where;
                for (std::size_t i = 16, n = 0; i < 128; ++i) {
                    const auto b = static_cast<std::uint16_t>(r[kCg + 2 * i] | r[kCg + 2 * i + 1] << 8);
                    if (out->cgram[i] != b && n++ < 6) {
                        char t[32];
                        std::snprintf(t, sizeof(t), " %zu:%04X/%04X", i, out->cgram[i], b);
                        where += t;
                    }
                }
                std::printf("     Karte %d Bild %d: CGRAM anders:%s\n", map, f, where.c_str());
            }
        }
    }
    finish();
    if (total_frames == 0) return skip("kein Bild der Aufnahme auf einer Feldkarte verglichen");
    check(bank_ok == bank_checked, "Bank $7F bis $A000 beim Füllen gleich in " + std::to_string(bank_ok) + " von " +
                                       std::to_string(bank_checked) + " Abzügen");
}

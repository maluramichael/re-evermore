// Schriften und Texte (engine/text). Synthetische Fälle ohne ROM; mit der Europa-ROM
//  (a) alle 3080 Texte gegen die Ausgabe des Python-Decoders (secret-of-evermore-re tools/text_dump.py --ref,
//      liegt nur lokal unter .local/text/dialogue_ref.txt, weil sie Spieltext enthält),
//  (b) gesetzte Textfenster byte-genau gegen Mesen-Abzüge des Spiels (secret-of-evermore-re
//      tools/text_probe.py, abgelegt unter .local/text/oracle/<fall>_{vram,wram}.bin): Kacheln und Tilemap.
#include "os_compat.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "autopilot/autopilot.h"
#include "check.h"
#include "codec/codecs.h"
#include "core/bytes.h"
#include "core/strings.h"
#include "game/game_data.h"
#include "rom/rom_check.h"
#include "scene/text_screen_snes.h"
#include "script/text_box.h"
#include "support.h"
#include "text/dialogue.h"
#include "text/font.h"
#include "text/language.h"
#include "text/window.h"
#include "text/window_snes.h"

using namespace evermore;
using evermore::test::check;

namespace {

std::vector<std::uint8_t> load_europe(const std::string& rom_dir) {
    std::vector<std::uint8_t> rom;
    const std::string p = rom_dir + "/Secret of Evermore (Europe).sfc";
    load_rom(std::wstring(p.begin(), p.end()), rom);
    return rom;
}

std::vector<std::uint8_t> read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::string hex(const std::vector<std::uint8_t>& v) {
    static const char* d = "0123456789abcdef";
    std::string s;
    for (std::uint8_t b : v) {
        s += d[b >> 4];
        s += d[b & 15];
    }
    return s;
}

// WRAM image with one window record.
std::vector<std::uint8_t> window_memory(std::uint16_t record, const WindowPlacement& p) {
    std::vector<std::uint8_t> memory(0x20000);
    write_u16(memory, record + script::kTextRow, static_cast<std::uint16_t>(p.map_row));
    write_u16(memory, record + script::kTextCol, static_cast<std::uint16_t>(p.map_col));
    write_u16(memory, record + script::kTextVram, static_cast<std::uint16_t>(p.vram_word));
    write_u16(memory, record + script::kTextAttr, p.attr);
    return memory;
}

}  // namespace

EVERMORE_TEST(text_expand_synthetic) {
    // Folgetabelle mit "Hello!": prev 0 Nibble 1 -> 'H', danach Eintrag 0 (Nibble 14 einmal, 15 zweimal),
    // ein ausgerichtetes Literal 'o', Nibble 3 -> '!', ein Literal 0 beendet.
    std::vector<std::uint8_t> rom(kTextFollowTable + 256 * 14 + 0x100, 0);
    rom[kTextFollowOperand] = kTextFollowTable & 0xFF;
    rom[kTextFollowOperand + 1] = (kTextFollowTable >> 8) & 0xFF;
    auto f = [&](unsigned prev, unsigned slot, char c) {
        rom[kTextFollowTable + 14 * prev + slot] = static_cast<std::uint8_t>(c);
    };
    f(0, 1, 'H');
    f('H', 0, 'e');
    f('e', 0, 'l');
    f('l', 0, 'l');
    f('o', 3, '!');
    const std::vector<std::uint8_t> msg = {0xE1, 0x0F, 0x6F, 0x03, 0x00};
    for (size_t i = 0; i < msg.size(); ++i) rom[0x10 + i] = msg[i];
    const auto out = text_expand(rom, 0x10);
    check(std::string(out.begin(), out.end()) == std::string("Hello!\0", 7), "Entpacker: Folgetabelle, Läufe, Literal");
    // Geteiltes Literal: unteres Nibble 0, dann oberes Nibble dieses Bytes und unteres des nächsten.
    std::vector<std::uint8_t> rom2(kTextFollowTable + 256 * 14 + 0x100, 0);
    rom2[kTextFollowOperand] = kTextFollowTable & 0xFF;
    rom2[kTextFollowOperand + 1] = (kTextFollowTable >> 8) & 0xFF;
    rom2[kTextFollowTable + 14 * 'A' + 2] = 0;  // prev 'A', Nibble 2 -> Ende
    rom2[0x10] = 0x10;                          // unteres Nibble 0, oberes 1
    rom2[0x11] = 0x24;                          // unteres Nibble 4 -> Literal 0x41 'A', oberes 2 -> Ende
    const auto out2 = text_expand(rom2, 0x10);
    check(out2 == std::vector<std::uint8_t>{0x41, 0x00}, "Entpacker: geteiltes Literal");
}

EVERMORE_TEST(text_tokens_synthetic) {
    const std::vector<std::uint8_t> raw = {0x96, 'H', 'i', 0x80, 0x1F, 0x80, 0x20, 0x81, 0x0A, 0xE5, 0x5F, 0x00, 'x'};
    const auto t = text_tokens(raw);
    check(t.size() == 10, "Bausteine bis zur ersten Null");
    check(t[3].kind == TextTokenKind::Pause && t[3].arg == 0x1F, "Pause mit Dauer");
    check(t[4].kind == TextTokenKind::Space && t[5].kind == TextTokenKind::Control && t[5].code == 0x81,
          "Leerzeichen und Name des Jungen");
    check(text_readable(raw) == "{SLOW}Hi{PAUSE:1F} {NAME:Boy}{BR}é…{END}", "lesbare Form");
    check(glyph_index('A') == 0x21 && glyph_index(0xC0) == 0x67 && glyph_index(0xF3) == 0x9A, "Glyphenindex");
    check(text_pause_frames(0x3D, 0x80) == 0x1E && text_pause_frames(0x69, 0x81) == 180,
          "Pausenlänge mit drittem Byte");
    check(text_control_name(0x09) == "{TAB}" && text_control_name(0x99) == "{UNINVERT}" &&
              text_control_name(0xA1) == "{VALUE:1}" && text_control_name(0xA8) == "{VALUE:8}" &&
              text_control_name(0x88).empty() && text_control_name(0xA9).empty() && text_control_name('A').empty(),
          "control code names, unknown codes have none");
}

EVERMORE_TEST_DATA(text_fonts) {
    const auto rom = load_europe(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const Font f0 = read_font(rom, 0), f1 = read_font(rom, 1);
    check(f0.height == 12 && f0.columns == 2 && f1.height == 12 && f1.columns == 2,
          "zwei Schriften, 12 Zeilen, 2 Spalten");
    const Glyph& a = f0.glyphs[glyph_index('A')];
    check(a.width == 6 && a.rows[1] == 0x7800 && a.rows[2] == 0xCC00, "Schrift 0: 'A' 6 Pixel breit");
    check(f0.glyphs[glyph_index('W')].width == 10 && f1.glyphs[glyph_index('i')].width == 1, "Breiten aus der Tabelle");
}

namespace {

// Alle Texte entpacken; Fehler werden als Prüfung gemeldet.
std::vector<std::vector<std::uint8_t>> decode_all(const std::vector<std::uint8_t>& rom, int& decoded) {
    decoded = 0;
    std::vector<std::vector<std::uint8_t>> raws(kTextCount);
    for (int i = 0; i < kTextCount; ++i) {
        try {
            raws[i] = text_raw(rom, i);
            decoded += (!raws[i].empty() && raws[i].back() == 0) ? 1 : 0;
        } catch (const std::exception& e) {
            check(false, "Text " + std::to_string(i) + ": " + e.what());
        }
    }
    return raws;
}

}  // namespace

EVERMORE_TEST_DATA(text_all_decode) {
    const auto rom = load_europe(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    int decoded = 0;
    const auto raws = decode_all(rom, decoded);
    check(decoded == kTextCount, "alle 3080 Texte entpackt (" + std::to_string(decoded) + ")");
    check(text_readable(raws[533]).find("That was some landing!") != std::string::npos, "Text 533: Bruchlandung");
    // Der Setzer endet bei 0x88, 0x89, 0x95, wo das Spiel hängen bliebe (text/window.cpp); kein Text enthält sie.
    int hang = 0;
    for (const auto& raw : raws)
        for (const TextToken& t : text_tokens(raw))
            hang += t.kind == TextTokenKind::Control && (t.code == 0x88 || t.code == 0x89 || t.code == 0x95);
    check(hang == 0, "kein Text mit 0x88, 0x89 oder 0x95 (" + std::to_string(hang) + ")");
}

// Vergleich mit der Python-Ausgabe (Bytes und lesbare Form), nur mit der lokalen Referenz.
EVERMORE_TEST_DATA(text_all_match_python) {
    const std::string ref = rom_dir + "/../text/dialogue_ref.txt";
    std::ifstream in(ref, std::ios::binary);
    if (!in) return evermore::test::skip(ref + " fehlt (tools/text_dump.py --ref)");
    const auto rom = load_europe(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    int decoded = 0;
    const auto raws = decode_all(rom, decoded);
    int same = 0, lines = 0;
    std::string line;
    while (evermore::test::read_line(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t t1 = line.find('\t'), t2 = line.find('\t', t1 + 1);
        if (t1 == std::string::npos || t2 == std::string::npos) continue;
        const int id = std::stoi(line.substr(0, t1));
        ++lines;
        if (id < 0 || id >= kTextCount) continue;
        const bool ok =
            line.substr(t1 + 1, t2 - t1 - 1) == hex(raws[id]) && line.substr(t2 + 1) == text_readable(raws[id]);
        if (ok)
            ++same;
        else if (lines - same <= 3)
            check(false, "Text " + std::to_string(id) + " weicht von Python ab");
    }
    check(lines == kTextCount && same == kTextCount,
          "alle Texte gleich der Python-Ausgabe (" + std::to_string(same) + " von " + std::to_string(lines) + ")");
    evermore::test::progress("texts_decoded", same, kTextCount);
}

namespace {

// Ein Textfenster an einem Prüfpunkt: die Fensterdefinition, wie das Spiel sie anlegt (aus der Fensterstruktur im
// WRAM des Abzugs abgelesen und dort geprüft), und was hineingeschrieben wird. Nur IDs und Offsets, kein Spieltext.
struct TextPiece {
    int id;  // Text-ID, oder -1 für einen unkomprimierten String am Dateioffset off
    std::size_t off;
    int font;
};

struct WindowCase {
    const char* dump;  // .local/text/oracle/<dump>_{vram,wram}.bin
    unsigned wram;     // Fensterstruktur im WRAM ($7E:xxxx)
    int map_row, map_col, vram_word, width, height, margin, top, line_gap;
    unsigned flags;  // Flags vor dem ersten Text (0x10: der Aufrufer zentriert)
    std::vector<TextPiece> texts;
    int stops;    // letzter Text bis zu diesem Halt (0: bis zum Ende)
    bool grid;    // Zeichenraster der Namenseingabe statt Text
    bool border;  // Rahmen um das Fenster
};

// Namenseingabe (START im Titel, leerer Spielstand), Abspann im Vorspann, Untertitel im Vorspann (Podunk 1965).
const std::vector<WindowCase> kWindowCases = {
    {"name_entry", 0x34D, 1, 2, 0x0C00, 20, 3, 0, 7, 1, 0, {{-1, 0x52065, 0}}, 0, false, false},
    {"name_entry", 0x379, 5, 2, 0x0E80, 13, 2, 0, 2, 1, 0, {}, 0, false, true},
    {"name_entry", 0x3A5, 9, 2, 0x1100, 28, 8, 0, 4, 1, 0, {}, 0, true, true},
    {"name_entry", 0x435, 19, 2, 0x1880, 28, 6, 0, 4, 1, 0, {{-1, 0x5207A, 0}}, 0, false, true},
    {"credits_1",
     0x34D,
     4,
     4,
     0x0C00,
     24,
     20,
     4,
     4,
     0,
     0,
     {{418, 0, 1}, {419, 0, 0}, {420, 0, 1}, {421, 0, 0}},
     0,
     false,
     false},
    {"intro_494", 0x34D, 10, 4, 0x0C00, 24, 6, 4, 4, 0, 0x10, {{494, 0, 0}}, 0, false, false},
    {"intro_495", 0x34D, 10, 4, 0x0C00, 24, 6, 4, 4, 0, 0x10, {{495, 0, 0}}, 0, false, false},
    {"intro_498", 0x34D, 21, 6, 0x0C00, 20, 6, 4, 4, 0, 0, {{498, 0, 0}}, 1, false, false},
    {"intro_500", 0x34D, 21, 6, 0x0C00, 20, 6, 4, 4, 0, 0, {{499, 0, 0}, {500, 0, 0}}, 0, false, false},
    {"intro_503", 0x34D, 21, 6, 0x0C00, 22, 7, 4, 4, 0, 0, {{503, 0, 0}}, 0, false, false},
    {"intro_505", 0x34D, 21, 6, 0x0C00, 22, 7, 4, 4, 0, 0, {{504, 0, 0}, {505, 0, 0}}, 0, false, false},
    {"intro_523", 0x34D, 13, 6, 0x0C00, 20, 7, 4, 4, 0, 0, {{523, 0, 0}}, 1, false, false},
    {"intro_524", 0x34D, 20, 6, 0x0C00, 20, 7, 4, 4, 0, 0, {{524, 0, 0}}, 1, false, false},
    {"intro_525", 0x34D, 20, 6, 0x0C00, 20, 7, 4, 4, 0, 0, {{525, 0, 0}}, 1, false, false},
};

TextWindow make_window(const WindowCase& c) {
    TextWindow w;
    w.space = 4;
    w.spacing = 1;
    w.line_gap = c.line_gap;
    w.margin = c.margin;
    w.top = c.top;
    w.flags = c.flags;
    w.width = c.width;
    w.height = c.height;
    return w;
}

WindowPlacement make_placement(const WindowCase& c) {
    return {c.map_row, c.map_col, c.vram_word, 0};
}

int wram_word(const std::vector<std::uint8_t>& wram, unsigned at) {
    return wram[at] | wram[at + 1] << 8;
}

// Die Definition muss der Fensterstruktur im WRAM des Abzugs entsprechen.
bool definition_matches(const std::vector<std::uint8_t>& wram, const WindowCase& c, const TextWindow& w,
                        const WindowPlacement& p) {
    const auto f16 = [&](unsigned o) { return wram_word(wram, c.wram + o); };
    return f16(0x04) == w.space && f16(0x06) == w.spacing && f16(0x08) == w.line_gap && f16(0x0A) == w.margin &&
           f16(0x0C) == w.top && f16(0x14) == p.map_row && f16(0x16) == p.map_col && f16(0x1A) == p.vram_word &&
           f16(0x1C) == w.width && f16(0x1E) == w.height && f16(0x26) == kWindowPattern0 && f16(0x28) == p.attr;
}

// A text of the table, or the string at a ROM offset up to and with its zero.
std::vector<std::uint8_t> piece_bytes(const std::vector<std::uint8_t>& rom, const TextPiece& t) {
    if (t.id >= 0) return text_raw(rom, t.id);
    std::vector<std::uint8_t> raw;
    for (std::size_t o = t.off;; ++o) {
        raw.push_back(rom[o]);
        if (!rom[o]) break;
    }
    return raw;
}

void draw_texts(TextWindow& w, const Font (&fonts)[2], const std::vector<std::uint8_t>& rom, const WindowCase& c) {
    for (size_t i = 0; i < c.texts.size(); ++i) {
        const TextPiece& t = c.texts[i];
        const bool last = i + 1 == c.texts.size();
        text_draw(w, fonts[t.font], piece_bytes(rom, t), last && c.stops ? c.stops : 1 << 30);
    }
}

// Tilemap im Rechteck des Fensters, mit Rahmen
bool tilemap_matches(const TextWindow& w, const WindowPlacement& p, bool border,
                     const std::vector<std::uint8_t>& vram) {
    std::vector<std::uint8_t> map(0x10000, 0);
    text_window_tilemap(w, p, map);
    if (border) text_window_border(w, p, map);
    const int r0 = p.map_row - (border ? 1 : 0), c0 = p.map_col - (border ? 1 : 0);
    const int r1 = p.map_row + w.height + (border ? 1 : 0), c1 = p.map_col + w.width + (border ? 1 : 0);
    bool map_ok = true;
    for (int r = r0; r < r1; ++r)
        for (int col = c0; col < c1; ++col) {
            const std::size_t o = 0x1000 + static_cast<std::size_t>(r * 32 + col) * 2;
            map_ok = map_ok && map[o] == vram[o] && map[o + 1] == vram[o + 1];
        }
    return map_ok;
}

}  // namespace

EVERMORE_TEST(text_window_synthetic) {
    // Glyphe aus einer Zeile Pixel bei x = 3: Farbe 1 in Bitebene 0, Schatten (ein Pixel rechts, eine Zeile tiefer)
    // in Bitebene 1; Tilemap spaltenweise.
    Font f;
    f.height = 2;
    f.columns = 1;
    f.glyphs.resize(kFontGlyphs);
    f.glyphs[0x21].width = 3;
    f.glyphs[0x21].rows[0] = 0xE000;  // ###.....
    TextWindow w;
    w.width = 2;
    w.height = 1;
    const WindowPlacement p{1, 3, 0x10, 0};
    w.x = 3;
    w.y = 0;
    text_blit(w, f, 0x21, w.x, w.y);
    const auto tiles = text_window_tiles(w, WindowPattern{});
    check(tiles.size() == 32 && tiles[0] == 0x1C && tiles[1] == 0x00 && tiles[2] == 0x00 && tiles[3] == 0x0E,
          "Glyphe Farbe 1, Schatten Farbe 2");
    std::vector<std::uint8_t> vram(0x10000, 0);
    text_window_tilemap(w, p, vram);
    const std::size_t m = 0x1000 + (1 * 32 + 3) * 2;
    check(vram[m] == 0x02 && vram[m + 1] == 0x20 && vram[m + 2] == 0x03, "Tilemap: Kachel vram_word / 8, Priorität");
    text_window_border(w, p, vram);
    check(vram[0x1000 + (0 * 32 + 2) * 2] == 0xF0 && vram[0x1000 + (2 * 32 + 5) * 2] == 0xF7, "Rahmen um das Fenster");
}

// Fenster 23x7 an Zeile 4, Spalte 10 ("Carltron" im Vorspann, Prüfpunkte 66 bis 72): die letzte Spalte liegt hinter
// Tilemap-Spalte 31 und landet wie im Original ($8CB097, $8CB1AC) am Anfang der nächsten Zeile.
EVERMORE_TEST(text_window_past_right_edge) {
    TextWindow w;
    w.width = 23;
    w.height = 7;
    const WindowPlacement p{4, 10, 0x0C00, 0};
    std::vector<std::uint8_t> vram(0x10000, 0x55);
    const auto entry = [&vram](int row, int col) {
        const std::size_t at = 0x1000 + static_cast<std::size_t>(row * 32 + col) * 2;
        return static_cast<std::uint16_t>(vram[at] | vram[at + 1] << 8);
    };
    text_window_tilemap(w, p, vram);
    const int first = 0x2180;
    check(entry(5, 0) == first + 22 * 7 && entry(11, 0) == first + 22 * 7 + 6 && entry(4, 0) == 0x5555,
          "Spalte 22 steht in Spalte 0 eine Zeile tiefer");
    text_window_close_map(w, p, vram);
    check(entry(3, 0) == 0x5555 && entry(4, 0) == 0x03FF && entry(12, 1) == 0x03FF && entry(13, 0) == 0x5555 &&
              entry(3, 9) == 0x03FF,
          "Schließen samt Rand läuft ebenso in die nächste Zeile (Zeile 3, Spalte 0 bleibt)");
}

EVERMORE_TEST_DATA(text_windows_match_oracle) {
    const auto rom = load_europe(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const std::string dir = rom_dir + "/../text/oracle/";
    const Font fonts[2] = {read_font(rom, 0), read_font(rom, 1)};
    int same = 0, run = 0;
    for (const WindowCase& c : kWindowCases) {
        const auto vram = read_file(dir + c.dump + "_vram.bin");
        const auto wram = read_file(dir + c.dump + "_wram.bin");
        if (vram.size() != 0x10000 || wram.size() != 0x20000)
            return evermore::test::skip(std::string("Abzug ") + c.dump + " fehlt in " + dir + " (tools/text_probe.py)");
        ++run;
        char name[64];
        std::snprintf(name, sizeof name, "%s $%04X", c.dump, c.wram);
        TextWindow w = make_window(c);
        const WindowPlacement p = make_placement(c);
        check(definition_matches(wram, c, w, p), std::string(name) + ": Fensterdefinition gleich der Struktur im WRAM");
        text_window_clear(w);
        if (c.grid) {
            const auto codes = name_chars(rom);
            text_draw_grid(w, fonts[0], codes, wram_word(wram, c.wram + 0x2E));
        }
        draw_texts(w, fonts, rom, c);
        const std::size_t base = static_cast<std::size_t>(p.vram_word) * 2;
        size_t eq = 0;
        const auto tiles = text_window_tiles(w, window_pattern(rom));
        for (size_t i = 0; i < tiles.size(); ++i) eq += tiles[i] == vram[base + i] ? 1 : 0;
        const bool map_ok = tilemap_matches(w, p, c.border, vram);
        const bool ok = eq == tiles.size() && map_ok;
        same += ok ? 1 : 0;
        check(ok, std::string(name) + ": Kacheln " + std::to_string(eq) + "/" + std::to_string(tiles.size()) +
                      (map_ok ? ", Tilemap gleich" : ", Tilemap weicht ab"));
    }
    check(same == run,
          "alle Textfenster gleich dem Spiel (" + std::to_string(same) + " von " + std::to_string(run) + ")");
    evermore::test::progress("text_windows_oracle", same, run);
}

// Textanzeige der Skripte (scene/text_screen_snes.h): Schließen setzt das Fenster samt einer Kachel Rand auf $03FF und
// lässt den Rest der Tilemap; im Bild steht erst, was write() aus dem Abbild übernimmt.
EVERMORE_TEST_DATA(text_screen_close) {
    const auto rom = load_europe(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    TextScreenSnes screen(rom);
    TextWindow window;
    window.width = 10;
    window.height = 3;
    constexpr int kRow = 5, kCol = 4;
    TextScreen text;
    text.main.content = window;
    const WindowPlacement place{kRow, kCol, 0x0C00, 0x2000};
    const std::vector<std::uint8_t> memory = window_memory(text.main.record, place);
    screen.fill(0, 28, 0, 32, kBg3BlankEntry);
    screen.place(window, place);
    const auto entry = [&](int row, int col) {
        return read_u16(screen.vram, kBg3MapByte + 2 * static_cast<std::size_t>(row * 32 + col));
    };
    check(entry(kRow, kCol) != kBg3BlankEntry && entry(kRow + 2, kCol + 9) != kBg3BlankEntry, "Fenster eingetragen");

    PpuState shown;
    screen.write(shown, text, memory);
    check(read_u16(shown.vram, kBg3MapByte + 2 * (kRow * 32 + kCol)) == entry(kRow, kCol),
          "write übernimmt die Tilemap ins Bild");
    check(shown.cgram[1] != 0 || shown.cgram[2] != 0, "Textfarben 1-3 im Bild");

    screen.close(window, place);
    bool closed = true, outside = true;
    for (int row = 0; row < 28; ++row)
        for (int col = 0; col < 32; ++col) {
            const bool inside = row >= kRow - 1 && row <= kRow + 3 && col >= kCol - 1 && col <= kCol + 10;
            if (inside && entry(row, col) != kBg3ClosedEntry) closed = false;
            if (!inside && entry(row, col) != kBg3BlankEntry) outside = false;
        }
    check(closed, "Fenster und ein Rand Kachel ringsum auf $03FF");
    check(outside, "übrige Tilemap bleibt");
    check(read_u16(shown.vram, kBg3MapByte + 2 * (kRow * 32 + kCol)) != kBg3ClosedEntry,
          "das Bild zeigt das Fenster, bis write() es übernimmt");
    screen.write(shown, text, memory);
    check(read_u16(shown.vram, kBg3MapByte + 2 * (kRow * 32 + kCol)) == kBg3ClosedEntry, "danach ist es zu");
}

// The second window of the display ($0435) puts nothing into VRAM while it is closed; open, its tiles go where its own
// record says.
EVERMORE_TEST(text_screen_second_window) {
    constexpr std::size_t kPattern = 0x040000 + kWindowPattern0;
    std::vector<std::uint8_t> rom(0x50000);
    std::fill_n(rom.begin() + kPattern, 16, std::uint8_t{0x5A});
    TextScreenSnes screen(rom);
    TextScreen text;
    text.second.content.width = 2;
    text.second.content.height = 1;
    constexpr std::size_t kTiles = 0x1880 * 2, kTilesEnd = kTiles + 2 * 16;
    const std::vector<std::uint8_t> memory = window_memory(text.second.record, {2, 20, 0x1880});

    const std::vector<std::uint8_t> before = screen.vram;
    PpuState shown;
    screen.write(shown, text, memory);
    check(screen.vram == before, "closed: VRAM unchanged");

    text.second.open = true;
    screen.write(shown, text, memory);
    check(std::all_of(shown.vram.begin() + kTiles, shown.vram.begin() + kTilesEnd,
                      [](std::uint8_t b) { return b == 0x5A; }) &&
              shown.vram[kTiles - 1] == 0 && shown.vram[kTilesEnd] == 0,
          "open: its tiles at $1880, nothing beside them");
}

// Kartenlader ($8CB397 lädt nur die Zeilen 0-27): von der Namenseingabe kommen nur die Zeilen 28-31 der BG3-Tilemap
// ($1700-$17FF) zurück, die Fensterkacheln ab $1800 behalten ihre Reste (Abzüge 42/43: die Spalte 19 des
// Kinofensters übersteht den Wechsel).
EVERMORE_TEST(text_screen_map_load_keeps_window_tiles) {
    const std::vector<std::uint8_t> blank_rom(0x50000, 0);
    TextScreenSnes screen(blank_rom);
    std::fill(screen.vram.begin(), screen.vram.end(), std::uint8_t{0x11});
    screen.reset_map(std::vector<std::uint8_t>(0x10000, 0x22));
    check(screen.vram[0x1000] == 0xFF && screen.vram[0x1700] == 0x22 && screen.vram[0x17FF] == 0x22 &&
              screen.vram[0x1800] == 0x11 && screen.vram[0x205A] == 0x11 && screen.vram[0x3E8F] == 0x11,
          "nur $1700-$17FF kommen aus dem Bild davor");
}

// Zweite Fassung (#3430): Folgetabelle aus ihrem Code, Text-ID aus ihrem Skript an derselben Stelle. Die Stellen
// sind SNES-Adressen der Textworte in der englischen ROM.
EVERMORE_TEST_DATA(text_second_language) {
    const auto base = load_europe(rom_dir);
    if (base.empty()) return;
    const auto languages = find_text_languages(base, rom_dir);
    for (const TextLanguage& l : languages) {
        const std::string name = l.name;
        const auto at = [&](std::uint32_t operand) { return text_readable(language_text(l, base, operand)); };
        // 0x93E8D3: Startskript der Karte 49, die Sprachen haben davor einen Befehl mehr (Abstand vom Ende).
        // 0x9891FF: Text 1941, in der deutschen Fassung 1943.
        check(!at(0x93E8D3).empty() && !at(0x9891FF).empty(), name + ": beide Stellen gefunden");
        check(at(0x9891FF) != text_readable(text_raw(base, 1941)), name + ": übersetzt");
        if (name == "german") {
            check(at(0x93E8D3) == "GROSSOSTHEIM, DEUTSCHLAND{END}", "deutsch, Karte 49: " + at(0x93E8D3));
            check(starts_with(at(0x9891FF), "{SLOW}Hey, Junge!"), "deutsch, 1941: " + at(0x9891FF));
            // Davor steht deutsch ein Befehl mehr: der Abstand allein träfe den Nachbartext, die Nachbarbytes nicht.
            const int german_id = rom_snes_u16(l.rom, 0x17A949 + 1) / 3;
            check(at(0x97AF5D) == text_readable(text_raw(l.rom, german_id)), "deutsch, 0x97AF5D: " + at(0x97AF5D));
        }
        check(at(0x93E8D2).empty(), name + ": keine Textstelle, kein Text");

        // Menütexte und Namen: gegen die Namenstabelle der Sprach-ROM, die ihre Versätze selbst nennt.
        text_language() = &l;
        const std::size_t bank = name == "german" ? 0x50000 : 0x40000;
        int wrong = 0;
        for (std::uint32_t id = 0; id < 162; ++id) {
            const std::uint32_t entry = 0xE0000u + rom_snes_u16(base, 0xE8000 + 2 * id);
            const std::size_t theirs = bank + rom_snes_u16(l.rom, 0xE0000 + rom_snes_u16(l.rom, 0xE8000 + 2 * id));
            const std::string_view expected(reinterpret_cast<const char*>(l.rom.data() + theirs));
            wrong += translated(0xC50000u + rom_snes_u16(base, entry)) != expected;
        }
        check(wrong == 0, name + ": 162 Namen, falsch " + std::to_string(wrong));
        // Formelnamen und -beschreibungen ($C5:036F, $C5:03B7), Waffenbeschreibungen ($C5:0060, davor "keine Waffe").
        int missing = 0;
        for (const auto& [table, count] : {std::pair{0x5036Fu, 35u}, {0x503B7u, 35u}, {0x50060u, 12u}})
            for (std::uint32_t i = 0; i < count; ++i)
                missing += translated(0xC50000u + rom_snes_u16(base, table + 2 * i)).empty();
        check(missing == 0, name + ": Namen und Beschreibungen ohne Gegenstück " + std::to_string(missing));
        // Gegnernamen (Zielwahl): "Guardbot" bei $C5:16E6.
        check(translated(0xC516E6) != "Guardbot" && !translated(0xC516E6).empty(), name + ": Gegnername");
        check(translated(0xC51F79) != "Window Prefs" && !translated(0xC51F79).empty(), name + ": Menütitel");
        if (name == "german") check(translated(0xC52210) == "Spiel sichern!", "deutsch: Speicherseite");
        text_language() = nullptr;
        check(translated(0xC51F79).empty(), "ohne Sprache keine Übersetzung");
    }
    if (!languages.empty()) evermore::test::progress("text_languages", static_cast<int>(languages.size()), 3);
}

// Der ganze Weg im Spiel: Textbefehl der VM, Zuordnung, Setzer. Erster Text des Vorspanns (Karte 49).
EVERMORE_TEST_DATA(text_language_in_game) {
    const auto base = load_europe(rom_dir);
    if (base.empty()) return;
    const auto languages = find_text_languages(base, rom_dir);
    if (languages.empty()) return;
    const auto route = std::filesystem::temp_directory_path() / "evermore-lang-route";
    std::filesystem::create_directories(route);
    std::filesystem::copy_file(std::filesystem::path(__FILE__).parent_path() / "playthrough" / "01_start.route",
                               route / "01_start.route", std::filesystem::copy_options::overwrite_existing);
    std::ofstream(route / "02_text.route") << "step 5\nwait map 49 limit=2000\nwait frames 150\nshot podunk\n";
    const game::GameData data(base, Sram{});
    const auto shot = [&](const char* name) {
        select_text_language(languages, name);
        Image out;
        autopilot::Options a;
        a.route = route;
        a.picture = [&out](const std::string& mark, const Image& img) {
            if (ends_with(mark, "podunk")) out = img;
        };
        autopilot::play(data, a);
        return out.pixels;
    };
    const auto english = shot("english"), german = shot("german");
    text_language() = nullptr;
    std::filesystem::remove_all(route);
    check(!english.empty() && !german.empty(), "beide Läufe kommen beim Text an");
    check(english != german, "der Vorspann zeigt den deutschen Text");
}

// Found 30 talons: a script puts the amount into $2537, the text has code $A1.
EVERMORE_TEST(text_inserted_numbers) {
    std::vector<std::uint8_t> mem(0x3000);
    write_u16(mem, 0x2535, 7);
    write_u16(mem, 0x2537, 30);
    write_u16(mem, 0x2543, 12345);
    const auto texts = script::character_names(mem);
    check(texts[0x21] == "30" && texts[0x27] == "12,345", "codes $A1 and $A7 read $2537 and $2543");
    check(texts[0x28] == "7", "$A8 wraps to the first word");
    check(texts[0x22] == "0", "an empty word is 0");
}

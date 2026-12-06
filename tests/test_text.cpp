// Schriften und Texte (engine/text). Synthetische Fälle ohne ROM; mit der Europa-ROM alle 3080 Texte gegen die
// Ausgabe des Python-Decoders (secret-of-evermore-re tools/text_dump.py --ref, liegt nur lokal unter
// .local/text/dialogue_ref.txt, weil sie Spieltext enthält).
#include <windows.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include "check.h"
#include "codec/codecs.h"
#include "rom/rom_check.h"
#include "text/dialogue.h"
#include "text/font.h"

using namespace evermore;
using evermore::test::check;

namespace {

std::vector<std::uint8_t> load_europe(const std::string& rom_dir) {
    std::vector<std::uint8_t> rom;
    const std::string p = rom_dir + "/Secret of Evermore (Europe).sfc";
    load_rom(std::wstring(p.begin(), p.end()), rom);
    return rom;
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

}  // namespace

EVERMORE_TEST(text_expand_synthetic) {
    // Folgetabelle mit "Hello!": prev 0 Nibble 1 -> 'H', danach Eintrag 0 (Nibble 14 einmal, 15 zweimal),
    // ein ausgerichtetes Literal 'o', Nibble 3 -> '!', ein Literal 0 beendet.
    std::vector<std::uint8_t> rom(kTextFollowTable + 256 * 14 + 0x100, 0);
    auto f = [&](unsigned prev, unsigned slot, char c) { rom[kTextFollowTable + 14 * prev + slot] = static_cast<std::uint8_t>(c); };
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
}

EVERMORE_TEST_DATA(text_fonts) {
    const auto rom = load_europe(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    const Font f0 = read_font(rom, 0), f1 = read_font(rom, 1);
    check(f0.height == 12 && f0.columns == 2 && f1.height == 12 && f1.columns == 2, "zwei Schriften, 12 Zeilen, 2 Spalten");
    const Glyph& a = f0.glyphs[glyph_index('A')];
    check(a.width == 6 && a.rows[1] == 0x7800 && a.rows[2] == 0xCC00, "Schrift 0: 'A' 6 Pixel breit");
    check(f0.glyphs[glyph_index('W')].width == 10 && f1.glyphs[glyph_index('i')].width == 1, "Breiten aus der Tabelle");
}

EVERMORE_TEST_DATA(text_all_match_python) {
    const auto rom = load_europe(rom_dir);
    if (rom.empty()) return check(false, "Europa-ROM geladen");
    int decoded = 0;
    std::vector<std::vector<std::uint8_t>> raws(kTextCount);
    for (int i = 0; i < kTextCount; ++i) {
        try {
            raws[i] = text_raw(rom, i);
            decoded += (!raws[i].empty() && raws[i].back() == 0) ? 1 : 0;
        } catch (const std::exception& e) {
            check(false, "Text " + std::to_string(i) + ": " + e.what());
        }
    }
    check(decoded == kTextCount, "alle 3080 Texte entpackt (" + std::to_string(decoded) + ")");
    check(text_readable(raws[533]).find("That was some landing!") != std::string::npos, "Text 533: Bruchlandung");

    // Vergleich mit der Python-Ausgabe (Bytes und lesbare Form), nur wenn die lokale Referenz da ist.
    const std::string ref = rom_dir + "/../text/dialogue_ref.txt";
    std::ifstream in(ref, std::ios::binary);
    if (!in) {
        std::printf("  Hinweis: %s fehlt (tools/text_dump.py --ref), Vergleich mit Python ausgelassen\n", ref.c_str());
        return;
    }
    int same = 0, lines = 0;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t t1 = line.find('\t'), t2 = line.find('\t', t1 + 1);
        if (t1 == std::string::npos || t2 == std::string::npos) continue;
        const int id = std::stoi(line.substr(0, t1));
        ++lines;
        if (id < 0 || id >= kTextCount) continue;
        const bool ok = line.substr(t1 + 1, t2 - t1 - 1) == hex(raws[id]) && line.substr(t2 + 1) == text_readable(raws[id]);
        if (ok) ++same;
        else if (lines - same <= 3) check(false, "Text " + std::to_string(id) + " weicht von Python ab");
    }
    check(lines == kTextCount && same == kTextCount,
          "alle Texte gleich der Python-Ausgabe (" + std::to_string(same) + " von " + std::to_string(lines) + ")");
    evermore::test::progress("texts_decoded", same, kTextCount);
}

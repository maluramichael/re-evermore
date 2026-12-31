// Renderer mit synthetischen Bildern (ohne Spieldaten, läuft auch auf GitHub): Farbumrechnung, Austastung,
// Kachel und Scrollen, OBJ über BG, Farbmathematik, Fenster, Overscan, PNG über WIC. Das Verhalten selbst ist an
// Mesen-Abzügen geprüft (test_gfx_dump.cpp); diese Fälle halten die Grundlagen fest, wenn keine Abzüge da sind.
#include "os_compat.h"

#include <cstdio>
#include <string>

#include "check.h"
#include "core/bytes.h"
#include "gfx/ppu_dump.h"
#include "gfx/ppu_render.h"
#include "picture_file.h"
#include "scene/ppu_writer.h"
#include "sprite/actor.h"
#include "sprite/actor_fields.h"

using namespace evermore;
using evermore::test::check;

namespace {

void put_word(PpuState& s, int word, std::uint16_t v) {
    write_u16(s.vram, static_cast<std::size_t>(word) * 2, v);
}

// Mode 1, BG1: Zeichen ab Wort 0, Tilemap ab Wort 0x400 (BG1SC = 0x04). Kachel 1 ist voll mit Farbe 1 (4 bpp).
PpuState scene() {
    PpuState s;
    s.regs.inidisp = 0x0F;
    s.regs.bgmode = 0x01;
    s.regs.bgsc[0] = 0x04;
    s.regs.bg12nba = 0x00;
    s.regs.tm = 0x01;
    s.regs.vofs[0] = 0x3FF;  // -1: Bildzeile 0 zeigt BG-Zeile 0 (die PPU liest Zeile VOFS + Scanline)
    for (int y = 0; y < 8; ++y) put_word(s, 16 + y, 0x00FF);  // Kachel 1, Ebene 0 voll, Ebene 1 leer
    put_word(s, 0x400, 0x0801);                               // Tilemap (0,0): Kachel 1, Palette 2
    s.cgram[0] = 0x0000;
    s.cgram[2 * 16 + 1] = 0x0010;                                   // Rot 16
    for (std::size_t i = 0; i < 128; ++i) s.oam[i * 4 + 1] = 0xF0;  // alle OBJ unter das Bild
    return s;
}

}  // namespace

EVERMORE_TEST(gfx_color_conversion) {
    check(bgr555_to_argb(0x7FFF) == 0xFFFFFFFFu, "Weiß: 31 wird 255");
    check(bgr555_to_argb(0x001F) == 0xFFFF0000u && bgr555_to_argb(0x03E0) == 0xFF00FF00u &&
              bgr555_to_argb(0x7C00) == 0xFF0000FFu,
          "BGR555: Rot in Bit 0-4, Blau in Bit 10-14");
    check(bgr555_to_argb(0x0010) == 0xFF840000u, "16 wird 132 ((v << 3) | (v >> 2))");
}

EVERMORE_TEST(gfx_blank_and_brightness) {
    PpuState s = scene();
    s.regs.inidisp = 0x8F;
    Image a = render(s);
    check(a.width == 256 && a.height == 224, "Bild 256x224");
    check(a.at(0, 0) == 0xFF000000u && a.at(100, 100) == 0xFF000000u, "Zwangsaustastung: schwarz");
    s.regs.inidisp = 0x07;
    Image b = render(s);
    // Rot 16 bei Helligkeit 7: 16 * 7 / 15 = 7.
    check(b.at(0, 0) == bgr555_to_argb(7), "Helligkeit 7: Farbe * 7 / 15");
}

EVERMORE_TEST(gfx_tile_and_scroll) {
    PpuState s = scene();
    Image a = render(s);
    check(a.at(0, 0) == bgr555_to_argb(0x0010) && a.at(7, 7) == bgr555_to_argb(0x0010), "Kachel bei (0,0) bis (7,7)");
    check(a.at(8, 0) == bgr555_to_argb(0) && a.at(0, 8) == bgr555_to_argb(0), "daneben Hintergrundfarbe");
    s.regs.hofs[0] = 4;
    s.regs.vofs[0] = 2;  // Bildzeile 0 zeigt BG-Zeile 3
    Image b = render(s);
    check(b.at(3, 0) == bgr555_to_argb(0x0010) && b.at(4, 0) == bgr555_to_argb(0), "waagerecht um 4 verschoben");
    check(b.at(0, 4) == bgr555_to_argb(0x0010) && b.at(0, 5) == bgr555_to_argb(0),
          "senkrecht: VOFS 2 zeigt ab BG-Zeile 3");
    s.regs.hofs[0] = 0;
    s.regs.vofs[0] = 0x3FF;
    s.regs.bgmode = 0x11;  // BG1 mit 16x16-Kacheln: Kachel 1, 2, 17, 18; nur 1 ist gefüllt
    Image c = render(s);
    check(c.at(7, 7) == bgr555_to_argb(0x0010) && c.at(8, 0) == bgr555_to_argb(0) && c.at(15, 15) == bgr555_to_argb(0),
          "16x16: oben links Kachel 1, Rest leer");
}

EVERMORE_TEST(gfx_sprite_over_bg) {
    PpuState s = scene();
    s.regs.tm = 0x11;
    s.regs.obsel = 0x00;  // 8x8/16x16, Namensbasis 0: OBJ-Kachel 1 = dieselben Zeichen wie BG-Kachel 1
    s.oam[0] = 4;         // X
    s.oam[1] = 2;         // Y: erste Bildzeile 2
    s.oam[2] = 1;         // Kachel
    s.oam[3] = 0x30;      // Priorität 3, Palette 0
    s.cgram[128 + 1] = 0x7C00;
    Image a = render(s);
    check(a.at(4, 2) == bgr555_to_argb(0x7C00) && a.at(11, 9) == bgr555_to_argb(0x7C00),
          "OBJ bei (4,2) bis (11,9) vor BG1");
    check(a.at(3, 2) == bgr555_to_argb(0x0010) && a.at(4, 1) == bgr555_to_argb(0x0010), "daneben BG1");
    s.oam[3] = 0x00;  // Priorität 0: hinter BG1 (Mode 1: OBJ 0 unter BG1 mit Kachelpriorität 0)
    Image b = render(s);
    check(b.at(4, 2) == bgr555_to_argb(0x0010) && b.at(10, 9) == bgr555_to_argb(0x7C00),
          "Priorität 0 hinter BG1, daneben sichtbar");
}

// A figure on the level of the ground gets sprite priority 2 and is drawn behind scenery tiles with the priority bit,
// one that stands in front gets 3 and is drawn over them ($8FC708 to $CFC759).
EVERMORE_TEST(sprite_walks_behind_scenery) {
    std::vector<std::uint8_t> block(actor_field::kSize, 0);
    const Actor behind = actor_from_bytes(block, 0, 0);
    write_u16(block, actor_field::kVisibility, 0x1000);
    const Actor front = actor_from_bytes(block, 0, 0);
    check(behind.priority == 2 && front.priority == 3, "Ebene gleich: 2, vorn: 3");

    PpuState s = scene();
    s.regs.tm = 0x11;
    s.oam[0] = 4;
    s.oam[1] = 2;
    s.oam[2] = 1;
    s.cgram[128 + 1] = 0x7C00;
    put_word(s, 0x400, 0x2801);  // BG1 tile with priority bit
    s.oam[3] = static_cast<std::uint8_t>(behind.priority << 4);
    Image a = render(s);
    check(a.at(4, 2) == bgr555_to_argb(0x0010) && a.at(10, 9) == bgr555_to_argb(0x7C00),
          "behind the scenery tile, visible beside it");
    s.oam[3] = static_cast<std::uint8_t>(front.priority << 4);
    Image b = render(s);
    check(b.at(4, 2) == bgr555_to_argb(0x7C00), "in front of the scenery tile");
}

EVERMORE_TEST(gfx_color_math_and_window) {
    PpuState s = scene();
    s.regs.cgwsel = 0x00;   // feste Farbe statt Nebenbild
    s.regs.cgadsub = 0x41;  // halbe Addition auf BG1
    s.regs.fixed_color = 0x0008;
    Image a = render(s);
    check(a.at(0, 0) == bgr555_to_argb(12), "(16 + 8) / 2 = 12");
    check(a.at(8, 0) == bgr555_to_argb(0), "Hintergrund ohne Mathematik");
    s.regs.cgadsub = 0x81;  // Subtraktion
    check(render(s).at(0, 0) == bgr555_to_argb(8), "16 - 8 = 8");
    s.regs.cgadsub = 0x00;
    s.regs.w12sel = 0x02;  // BG1: Fenster 1, innen
    s.regs.wh0 = 2;
    s.regs.wh1 = 5;
    s.regs.tmw = 0x01;
    Image b = render(s);
    check(b.at(1, 0) == bgr555_to_argb(0x0010) && b.at(2, 0) == bgr555_to_argb(0) && b.at(5, 0) == bgr555_to_argb(0) &&
              b.at(6, 0) == bgr555_to_argb(0x0010),
          "Fenster 2..5 blendet BG1 aus");
    s.regs.w12sel = 0x03;  // umgekehrt
    Image c = render(s);
    check(c.at(1, 0) == bgr555_to_argb(0) && c.at(3, 0) == bgr555_to_argb(0x0010), "umgekehrtes Fenster");
}

EVERMORE_TEST(gfx_overscan_and_lines) {
    PpuState s = scene();
    s.regs.setini = 0x04;
    check(render(s).height == 239, "Overscan: 239 Zeilen");
    s.regs.setini = 0;
    PpuState::LineChange lc{4, s.regs};
    lc.regs.inidisp = 0x80;
    s.lines.push_back(lc);
    Image a = render(s);
    check(a.at(0, 3) == bgr555_to_argb(0x0010) && a.at(0, 4) == 0xFF000000u, "ab Zeile 4 ausgetastet");
}

EVERMORE_TEST(gfx_regs_text) {
    PpuRegs r;
    std::string err;
    check(parse_ppu_regs("inidisp=15\nbgsc2=8\nhofs1=300\nm7b=-181\nfixed_color=31\n", r, err) && r.inidisp == 15 &&
              r.bgsc[2] == 8 && r.hofs[1] == 300 && r.m7b == -181 && r.fixed_color == 31,
          "regs.txt gelesen");
    check(!parse_ppu_regs("inidsp=15\n", r, err), "Tippfehler im Schlüssel wird abgelehnt");
}

EVERMORE_TEST(ppu_reg_writer_latches) {
    PpuRegs r;
    PpuRegWriter w;
    w.write(r, 0x2100, 0x0F);
    w.write(r, 0x2109, 0x44);
    w.write(r, 0x212C, 0x13);
    w.write(r, 0x2133, 0x08);
    w.write(r, 0x2102, 0x77);  // OAM address: ignored
    check(r.inidisp == 0x0F && r.bgsc[2] == 0x44 && r.tm == 0x13 && r.setini == 0x08 && r.oamaddl == 0,
          "plain byte registers, $2102 ignored");
    w.write_pair(r, 0x210F, 0x0123);
    w.write_pair(r, 0x2114, 0x0155);
    check(r.hofs[1] == 0x123 && r.vofs[3] == 0x155, "BG2 HOFS and BG4 VOFS through the scroll latch");
    w.write_pair(r, 0x210D, 0x1234);
    check(r.hofs[0] == 0x234 && r.m7hofs == 0x1234, "$210D sets BG1 HOFS and M7HOFS");
    w.write_pair(r, 0x210E, 0x0567);
    check(r.vofs[0] == 0x167 && r.m7vofs == 0x0567, "$210E sets BG1 VOFS and M7VOFS");
    w.write_pair(r, 0x211B, 0x0100);
    w.write_pair(r, 0x2120, 0xFFE0);
    check(r.m7a == 0x0100 && r.m7y == -0x20 && r.m7b == 0, "Mode 7 words through their latch");
    w.write(r, 0x2132, 0x3F);
    w.write(r, 0x2132, 0xC5);
    check(r.fixed_color == 0x14BF, "$2132 sets the fixed color per channel");
}

EVERMORE_TEST(gfx_png_roundtrip) {
    Image img(3, 2);
    img.pixels = {0xFF123456u, 0xFF000000u, 0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu, 0xFFFFFFFFu};
    wchar_t tmp[MAX_PATH] = {};
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring path = std::wstring(tmp) + L"evermore_test_png.png";
    Image back;
    std::string err;
    check(save_png(img, path) && load_png(path, back, err), "PNG write and read " + err);
    check(back.width == img.width && back.height == img.height && back.pixels == img.pixels,
          "PNG round trip keeps every pixel, alpha included");
    DeleteFileW(path.c_str());
}

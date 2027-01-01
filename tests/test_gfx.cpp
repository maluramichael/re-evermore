// Renderer with synthetic pictures (without game data, runs on GitHub too): colour conversion, blanking, tile and
// scroll, OBJ over BG, colour math, windows, overscan, PNG via WIC. The behaviour itself is checked against Mesen
// dumps (test_gfx_dump.cpp); these cases hold on to the basics when no dumps are there.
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

// Mode 1, BG1: characters from word 0, tilemap from word 0x400 (BG1SC = 0x04). Tile 1 is full of colour 1 (4 bpp).
PpuState scene() {
    PpuState s;
    s.regs.inidisp = 0x0F;
    s.regs.bgmode = 0x01;
    s.regs.bgsc[0] = 0x04;
    s.regs.bg12nba = 0x00;
    s.regs.tm = 0x01;
    s.regs.vofs[0] = 0x3FF;  // -1: picture line 0 shows BG line 0 (the PPU reads line VOFS + scanline)
    for (int y = 0; y < 8; ++y) put_word(s, 16 + y, 0x00FF);  // tile 1, plane 0 full, plane 1 empty
    put_word(s, 0x400, 0x0801);                               // tilemap (0,0): tile 1, palette 2
    s.cgram[0] = 0x0000;
    s.cgram[2 * 16 + 1] = 0x0010;                                   // red 16
    for (std::size_t i = 0; i < 128; ++i) s.oam[i * 4 + 1] = 0xF0;  // all OBJ below the picture
    return s;
}

}  // namespace

EVERMORE_TEST(gfx_color_conversion) {
    check(bgr555_to_argb(0x7FFF) == 0xFFFFFFFFu, "white: 31 becomes 255");
    check(bgr555_to_argb(0x001F) == 0xFFFF0000u && bgr555_to_argb(0x03E0) == 0xFF00FF00u &&
              bgr555_to_argb(0x7C00) == 0xFF0000FFu,
          "BGR555: red in bits 0-4, blue in bits 10-14");
    check(bgr555_to_argb(0x0010) == 0xFF840000u, "16 becomes 132 ((v << 3) | (v >> 2))");
}

EVERMORE_TEST(gfx_blank_and_brightness) {
    PpuState s = scene();
    s.regs.inidisp = 0x8F;
    Image a = render(s);
    check(a.width == 256 && a.height == 224, "picture 256x224");
    check(a.at(0, 0) == 0xFF000000u && a.at(100, 100) == 0xFF000000u, "forced blank: black");
    s.regs.inidisp = 0x07;
    Image b = render(s);
    // Red 16 at brightness 7: 16 * 7 / 15 = 7.
    check(b.at(0, 0) == bgr555_to_argb(7), "brightness 7: colour * 7 / 15");
}

EVERMORE_TEST(gfx_tile_and_scroll) {
    PpuState s = scene();
    Image a = render(s);
    check(a.at(0, 0) == bgr555_to_argb(0x0010) && a.at(7, 7) == bgr555_to_argb(0x0010), "tile at (0,0) to (7,7)");
    check(a.at(8, 0) == bgr555_to_argb(0) && a.at(0, 8) == bgr555_to_argb(0), "background colour beside it");
    s.regs.hofs[0] = 4;
    s.regs.vofs[0] = 2;  // picture line 0 shows BG line 3
    Image b = render(s);
    check(b.at(3, 0) == bgr555_to_argb(0x0010) && b.at(4, 0) == bgr555_to_argb(0), "shifted by 4 horizontally");
    check(b.at(0, 4) == bgr555_to_argb(0x0010) && b.at(0, 5) == bgr555_to_argb(0),
          "vertically: VOFS 2 shows from BG line 3");
    s.regs.hofs[0] = 0;
    s.regs.vofs[0] = 0x3FF;
    s.regs.bgmode = 0x11;  // BG1 with 16x16 tiles: tile 1, 2, 17, 18; only 1 is filled
    Image c = render(s);
    check(c.at(7, 7) == bgr555_to_argb(0x0010) && c.at(8, 0) == bgr555_to_argb(0) && c.at(15, 15) == bgr555_to_argb(0),
          "16x16: tile 1 top left, the rest empty");
}

EVERMORE_TEST(gfx_sprite_over_bg) {
    PpuState s = scene();
    s.regs.tm = 0x11;
    s.regs.obsel = 0x00;  // 8x8/16x16, name base 0: OBJ tile 1 = the same characters as BG tile 1
    s.oam[0] = 4;         // X
    s.oam[1] = 2;         // Y: first picture line 2
    s.oam[2] = 1;         // tile
    s.oam[3] = 0x30;      // priority 3, palette 0
    s.cgram[128 + 1] = 0x7C00;
    Image a = render(s);
    check(a.at(4, 2) == bgr555_to_argb(0x7C00) && a.at(11, 9) == bgr555_to_argb(0x7C00),
          "OBJ at (4,2) to (11,9) in front of BG1");
    check(a.at(3, 2) == bgr555_to_argb(0x0010) && a.at(4, 1) == bgr555_to_argb(0x0010), "BG1 beside it");
    s.oam[3] = 0x00;  // priority 0: behind BG1 (mode 1: OBJ 0 below BG1 with tile priority 0)
    Image b = render(s);
    check(b.at(4, 2) == bgr555_to_argb(0x0010) && b.at(10, 9) == bgr555_to_argb(0x7C00),
          "priority 0 behind BG1, visible beside it");
}

// A figure on the level of the ground gets sprite priority 2 and is drawn behind scenery tiles with the priority bit,
// one that stands in front gets 3 and is drawn over them ($8FC708 to $CFC759).
EVERMORE_TEST(sprite_walks_behind_scenery) {
    std::vector<std::uint8_t> block(actor_field::kSize, 0);
    const Actor behind = actor_from_bytes(block, 0, 0);
    write_u16(block, actor_field::kVisibility, 0x1000);
    const Actor front = actor_from_bytes(block, 0, 0);
    check(behind.priority == 2 && front.priority == 3, "level equal: 2, front: 3");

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
    s.regs.cgwsel = 0x00;   // fixed colour instead of the sub screen
    s.regs.cgadsub = 0x41;  // half addition on BG1
    s.regs.fixed_color = 0x0008;
    Image a = render(s);
    check(a.at(0, 0) == bgr555_to_argb(12), "(16 + 8) / 2 = 12");
    check(a.at(8, 0) == bgr555_to_argb(0), "background without math");
    s.regs.cgadsub = 0x81;  // subtraction
    check(render(s).at(0, 0) == bgr555_to_argb(8), "16 - 8 = 8");
    s.regs.cgadsub = 0x00;
    s.regs.w12sel = 0x02;  // BG1: window 1, inside
    s.regs.wh0 = 2;
    s.regs.wh1 = 5;
    s.regs.tmw = 0x01;
    Image b = render(s);
    check(b.at(1, 0) == bgr555_to_argb(0x0010) && b.at(2, 0) == bgr555_to_argb(0) && b.at(5, 0) == bgr555_to_argb(0) &&
              b.at(6, 0) == bgr555_to_argb(0x0010),
          "window 2..5 hides BG1");
    s.regs.w12sel = 0x03;  // inverted
    Image c = render(s);
    check(c.at(1, 0) == bgr555_to_argb(0) && c.at(3, 0) == bgr555_to_argb(0x0010), "inverted window");
}

EVERMORE_TEST(gfx_overscan_and_lines) {
    PpuState s = scene();
    s.regs.setini = 0x04;
    check(render(s).height == 239, "overscan: 239 lines");
    s.regs.setini = 0;
    PpuState::LineChange lc{4, s.regs};
    lc.regs.inidisp = 0x80;
    s.lines.push_back(lc);
    Image a = render(s);
    check(a.at(0, 3) == bgr555_to_argb(0x0010) && a.at(0, 4) == 0xFF000000u, "blanked from line 4");
}

EVERMORE_TEST(gfx_regs_text) {
    PpuRegs r;
    std::string err;
    check(parse_ppu_regs("inidisp=15\nbgsc2=8\nhofs1=300\nm7b=-181\nfixed_color=31\n", r, err) && r.inidisp == 15 &&
              r.bgsc[2] == 8 && r.hofs[1] == 300 && r.m7b == -181 && r.fixed_color == 31,
          "regs.txt read");
    check(!parse_ppu_regs("inidsp=15\n", r, err), "a typo in the key is rejected");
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

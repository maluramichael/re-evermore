// Register auspacken und Zeilenablauf des Renderers; BG, OBJ und Farbmathematik liegen in eigenen Dateien
// (gfx/ppu_render_internal.h).
#include "gfx/ppu_render.h"

#include "core/color.h"
#include "gfx/ppu_render_internal.h"

namespace evermore {
namespace ppu_internal {
namespace {

void decode_layers(const PpuRegs& r, PpuLineConfig& c) {
    for (int i = 0; i < 4; ++i) {
        const std::size_t k = static_cast<std::size_t>(i);
        PpuLayerConfig& l = c.bg[i];
        l.tilemap = static_cast<std::uint16_t>((r.bgsc[k] & 0x7C) << 8);
        l.wide = (r.bgsc[k] & 1) != 0;
        l.tall = (r.bgsc[k] & 2) != 0;
        const std::uint8_t nba = i < 2 ? r.bg12nba : r.bg34nba;
        l.chr = static_cast<std::uint16_t>(((i & 1) ? (nba >> 4) & 7 : nba & 7) << 12);
        l.large = (r.bgmode & (0x10 << i)) != 0;
        l.hofs = r.hofs[k] & 0x3FF;
        l.vofs = r.vofs[k] & 0x3FF;
    }
}

// W12SEL, W34SEL, WOBJSEL: je Ebene zwei Bit für Fenster 1 (an, umgekehrt) und zwei für Fenster 2.
void decode_windows(const PpuRegs& r, PpuLineConfig& c) {
    const std::uint8_t sel[3] = {r.w12sel, r.w34sel, r.wobjsel};
    for (int k = 0; k < 3; ++k) {
        const std::uint8_t v = sel[k];
        const int o = 2 * k;
        c.win_active[0][o] = (v & 0x02) != 0;
        c.win_active[0][o + 1] = (v & 0x20) != 0;
        c.win_invert[0][o] = (v & 0x01) != 0;
        c.win_invert[0][o + 1] = (v & 0x10) != 0;
        c.win_active[1][o] = (v & 0x08) != 0;
        c.win_active[1][o + 1] = (v & 0x80) != 0;
        c.win_invert[1][o] = (v & 0x04) != 0;
        c.win_invert[1][o + 1] = (v & 0x40) != 0;
    }
    c.win_left[0] = r.wh0;
    c.win_right[0] = r.wh1;
    c.win_left[1] = r.wh2;
    c.win_right[1] = r.wh3;
    for (int i = 0; i < 4; ++i) c.logic[i] = static_cast<WindowLogic>((r.wbglog >> (2 * i)) & 3);
    c.logic[kObjLayer] = static_cast<WindowLogic>(r.wobjlog & 3);
    c.logic[kColorLayer] = static_cast<WindowLogic>((r.wobjlog >> 2) & 3);
}

void decode_math(const PpuRegs& r, PpuLineConfig& c) {
    c.clip = static_cast<MathRegion>((r.cgwsel >> 6) & 3);
    c.prevent = static_cast<MathRegion>((r.cgwsel >> 4) & 3);
    c.add_sub = (r.cgwsel & 0x02) != 0;
    c.direct = (r.cgwsel & 0x01) != 0;
    c.math_on = r.cgadsub & 0x3F;
    c.subtract = (r.cgadsub & 0x80) != 0;
    c.half = (r.cgadsub & 0x40) != 0;
    c.fixed = r.fixed_color & 0x7FFF;
}

void decode_obj(const PpuRegs& r, PpuLineConfig& c) {
    c.obj_size = (r.obsel >> 5) & 7;
    c.obj_base = static_cast<std::uint16_t>((r.obsel & 7) << 13);
    c.obj_gap = static_cast<std::uint16_t>((((r.obsel >> 3) & 3) + 1) << 12);
    c.obj_rotate = (r.oamaddh & 0x80) != 0;
    // Interne OAM-Adresse nach dem Rücksetzen am Bildende: (Wortadresse << 1); erstes OBJ = (Adresse & 0x1FC) >> 2.
    const int word = r.oamaddl | ((r.oamaddh & 1) << 8);
    c.obj_first = ((word << 1) & 0x1FC) >> 2;
}

// Prioritätsstufen der OBJ (Priorität 0 bis 3) je Modus; die BG-Stufen stehen bei den draw_bg-Aufrufen.
constexpr std::uint8_t kObjPrioMode0[4] = {3, 6, 9, 12};
constexpr std::uint8_t kObjPrioMode1[4] = {2, 4, 7, 10};
constexpr std::uint8_t kObjPrioMode2To4[4] = {2, 4, 6, 8};
constexpr std::uint8_t kObjPrioMode7[4] = {2, 4, 6, 7};

}  // namespace

PpuLineConfig decode_line_config(const PpuRegs& r) {
    PpuLineConfig c;
    c.blank = (r.inidisp & 0x80) != 0;
    c.brightness = r.inidisp & 0x0F;
    c.mode = r.bgmode & 7;
    c.bg3_high = (r.bgmode & 0x08) != 0;
    decode_layers(r, c);
    c.mosaic_size = ((r.mosaic >> 4) & 0x0F) + 1;
    c.mosaic_on = r.mosaic & 0x0F;
    c.tm = r.tm & 0x1F;
    c.ts = r.ts & 0x1F;
    c.tmw = r.tmw & 0x1F;
    c.tsw = r.tsw & 0x1F;
    decode_windows(r, c);
    decode_math(r, c);
    c.extbg = (r.setini & 0x40) != 0;
    c.overscan = (r.setini & 0x04) != 0;
    c.pseudo_hires = (r.setini & 0x08) != 0;
    c.obj_interlace = (r.setini & 0x02) != 0;
    decode_obj(r, c);
    return c;
}

PpuLayerTarget layer_target(const PpuLineConfig& c, int layer) {
    PpuLayerTarget t;
    t.layer = layer;
    t.main = (c.tm >> layer) & 1;
    t.sub = (c.ts >> layer) & 1;
    t.main_windows = window_count(c, layer, (c.tmw >> layer) & 1);
    t.sub_windows = window_count(c, layer, (c.tsw >> layer) & 1);
    t.math = ((c.math_on >> layer) & 1) ? kMathFlag : 0;
    return t;
}

// OBJ und BG-Ebenen mit den Prioritätsstufen des Modus (Hochauflösung, Mode 5 und 6, kommt hier nicht an).
void PpuRenderer::draw_layers(const PpuLineConfig& c, const PpuRegs& r, const PpuSpriteLine& spr, int scanline,
                              int mosaic, PpuLinePixels& ln) const {
    switch (c.mode) {
        case 0:
            draw_sprites(c, spr, kObjPrioMode0, ln);
            draw_bg(c, 0, 2, 8, 11, 0, scanline, mosaic, ln);
            draw_bg(c, 1, 2, 7, 10, 32, scanline, mosaic, ln);
            draw_bg(c, 2, 2, 2, 5, 64, scanline, mosaic, ln);
            draw_bg(c, 3, 2, 1, 4, 96, scanline, mosaic, ln);
            break;
        case 1:
            draw_sprites(c, spr, kObjPrioMode1, ln);
            draw_bg(c, 0, 4, 6, 9, 0, scanline, mosaic, ln);
            draw_bg(c, 1, 4, 5, 8, 0, scanline, mosaic, ln);
            draw_bg(c, 2, 2, 1, c.bg3_high ? 11 : 3, 0, scanline, mosaic, ln);
            break;
        case 2:
            draw_sprites(c, spr, kObjPrioMode2To4, ln);
            draw_bg(c, 0, 4, 3, 7, 0, scanline, mosaic, ln);
            draw_bg(c, 1, 4, 1, 5, 0, scanline, mosaic, ln);
            break;
        case 3:
            draw_sprites(c, spr, kObjPrioMode2To4, ln);
            draw_bg(c, 0, 8, 3, 7, 0, scanline, mosaic, ln);
            draw_bg(c, 1, 4, 1, 5, 0, scanline, mosaic, ln);
            break;
        case 4:
            draw_sprites(c, spr, kObjPrioMode2To4, ln);
            draw_bg(c, 0, 8, 3, 7, 0, scanline, mosaic, ln);
            draw_bg(c, 1, 2, 1, 5, 0, scanline, mosaic, ln);
            break;
        default:  // 7
            draw_sprites(c, spr, kObjPrioMode7, ln);
            draw_mode7(c, r, 0, 3, 3, scanline, mosaic, ln);
            if (c.extbg) draw_mode7(c, r, 1, 1, 5, scanline, mosaic, ln);
            break;
    }
}

// Hintergrundfarbe: CGRAM 0, wo Haupt- oder Nebenbild leer ist.
void PpuRenderer::fill_backdrop(const PpuLineConfig& c, PpuLinePixels& ln) const {
    for (std::size_t i = 0; i < kLineWidth; ++i) {
        if ((ln.main_flags[i] & kPrioMask) == 0) {
            ln.main[i] = s_.cgram[0];
            ln.main_flags[i] = (c.math_on & 0x20) ? kMathFlag : 0;
        }
        if (ln.sub_prio[i] == 0) ln.sub[i] = s_.cgram[0];
    }
}

// Hauptbild mit Helligkeit (INIDISP Bit 0-3) ins Bild.
void PpuRenderer::output_line(const PpuLineConfig& c, const PpuLinePixels& ln, int row, Image& img) const {
    for (int x = 0; x < kLineWidth; ++x) {
        std::uint16_t p = ln.main[static_cast<std::size_t>(x)];
        if (c.brightness != 15) {
            const int rr = (p & 31) * c.brightness / 15, gg = ((p >> 5) & 31) * c.brightness / 15,
                      bb = ((p >> 10) & 31) * c.brightness / 15;
            p = static_cast<std::uint16_t>(rr | (gg << 5) | (bb << 10));
        }
        img.at(x, row) = bgr555_to_argb(p);
    }
}

PpuLineConfig PpuRenderer::line_config(const PpuRegs& r) const {
    PpuLineConfig c = decode_line_config(r);
    c.tm &= static_cast<std::uint8_t>(~hidden_);
    c.ts &= static_cast<std::uint8_t>(~hidden_);
    return c;
}

Image PpuRenderer::run() {
    const PpuLineConfig first = line_config(s_.regs);
    const int height = first.overscan ? kSnesHeightOverscan : kSnesHeight;
    Image img(kSnesWidth, height, 0xFF000000u);

    // Register je Zeile: s_.regs am Bildanfang, ab lines[k].line die Werte daraus.
    std::size_t next = 0;
    const PpuRegs* regs = &s_.regs;
    auto regs_for = [&](int row) {
        while (next < s_.lines.size() && s_.lines[next].line <= row) regs = &s_.lines[next++].regs;
        return regs;
    };

    // Scanline 0: OBJ für Zeile 0 auswerten, Mosaikzähler setzen und einmal weiterzählen (wie am Ende jeder Zeile).
    const PpuRegs* cur = regs_for(0);
    PpuLineConfig c = line_config(*cur);
    PpuSpriteLine spr;
    evaluate_sprites(line_config(s_.regs), 0, spr);
    auto mosaic_step = [](int& counter, const PpuLineConfig& cfg) {
        if (counter) {
            --counter;
            if (cfg.mosaic_on && !counter) counter = cfg.mosaic_size;
        }
    };
    int mosaic = first.mosaic_on ? first.mosaic_size + 1 : 0;
    mosaic_step(mosaic, first);

    for (int row = 0; row < height; ++row) {
        const int scanline = row + 1;
        const bool hires = c.mode == 5 || c.mode == 6 || c.pseudo_hires;
        if (!c.blank && !hires) {
            PpuLinePixels ln;
            draw_layers(c, *cur, spr, scanline, mosaic, ln);
            fill_backdrop(c, ln);
            color_math(c, ln);
            output_line(c, ln, row, img);
        }
        // Ende der Zeile: OBJ der nächsten Zeile mit den Registern dieser Zeile auswerten, dann die Änderungen der
        // nächsten Zeile übernehmen (HDMA schreibt in der Austastlücke davor) und den Mosaikzähler weiterzählen.
        evaluate_sprites(c, scanline, spr);
        if (row + 1 < height) {
            cur = regs_for(row + 1);
            const PpuLineConfig n = line_config(*cur);
            if (!c.mosaic_on && n.mosaic_on) mosaic = n.mosaic_size + 1;
            mosaic_step(mosaic, n);
            c = n;
        }
    }
    return img;
}

}  // namespace ppu_internal

Image render(const PpuState& state, std::uint8_t hidden_layers, int mode7_shift) {
    return ppu_internal::PpuRenderer(state, hidden_layers, mode7_shift).run();
}

}  // namespace evermore

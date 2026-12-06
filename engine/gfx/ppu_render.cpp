#include "gfx/ppu_render.h"

#include <algorithm>
#include <array>

// Ablauf je Bildzeile (Zeile r = Scanline r + 1), wie die PPU und wie Mesen 2.1.1 (Core/SNES/SnesPpu.cpp, nur das
// Verhalten nachgebaut, kein Code übernommen):
//   1. OBJ der Zeile: in der Vorzeile ausgewertet (höchstens 32 im Bereich, höchstens 34 Kacheln geholt, die
//      Kacheln vom letzten gefundenen OBJ rückwärts; bei mehr als 34 fallen die der niedrigsten OAM-Nummern weg).
//   2. Haupt- und Nebenbild: OBJ und BG-Ebenen mit festen Prioritätsstufen je Modus, die höchste Stufe gewinnt;
//      Fenster blenden je Ebene aus, Rest ist Hintergrundfarbe (Haupt: CGRAM 0, Neben: feste Farbe).
//   3. Farbmathematik (Clip auf Schwarz, Verhindern, Addieren/Subtrahieren, Halbieren), dann Helligkeit.
namespace evermore {
namespace {

constexpr std::uint8_t kMath = 0x80;  // Pixel darf an der Farbmathematik teilnehmen (Hauptbild)
constexpr int kObj = 4, kColorWindow = 5;

struct LayerCfg {
    std::uint16_t tilemap = 0, chr = 0, hofs = 0, vofs = 0;  // Wortadressen, Scrollwerte 10 Bit
    bool wide = false, tall = false, large = false;
};

// Register einer Zeile, ausgepackt.
struct Cfg {
    bool blank = true;
    int brightness = 0;
    int mode = 0;
    bool bg3_high = false;
    LayerCfg bg[4];
    int mosaic_size = 1;
    std::uint8_t mosaic_on = 0;
    std::uint8_t tm = 0, ts = 0, tmw = 0, tsw = 0;
    bool win_active[2][6] = {}, win_invert[2][6] = {};
    int win_left[2] = {}, win_right[2] = {};
    std::uint8_t logic[6] = {};
    int clip_mode = 0, prevent_mode = 0;  // 0 nie, 1 außerhalb des Farbfensters, 2 innerhalb, 3 immer
    bool add_sub = false, direct = false;
    std::uint8_t math_on = 0;
    bool subtract = false, half = false;
    std::uint16_t fixed = 0;
    bool extbg = false, overscan = false, pseudo_hires = false, obj_interlace = false;
    int obj_size = 0;
    std::uint16_t obj_base = 0, obj_gap = 0;
    bool obj_rotate = false;
    int obj_first = 0;
};

Cfg decode(const PpuRegs& r) {
    Cfg c;
    c.blank = (r.inidisp & 0x80) != 0;
    c.brightness = r.inidisp & 0x0F;
    c.mode = r.bgmode & 7;
    c.bg3_high = (r.bgmode & 0x08) != 0;
    for (int i = 0; i < 4; ++i) {
        LayerCfg& l = c.bg[i];
        l.tilemap = static_cast<std::uint16_t>((r.bgsc[static_cast<std::size_t>(i)] & 0x7C) << 8);
        l.wide = (r.bgsc[static_cast<std::size_t>(i)] & 1) != 0;
        l.tall = (r.bgsc[static_cast<std::size_t>(i)] & 2) != 0;
        const std::uint8_t nba = i < 2 ? r.bg12nba : r.bg34nba;
        l.chr = static_cast<std::uint16_t>(((i & 1) ? (nba >> 4) & 7 : nba & 7) << 12);
        l.large = (r.bgmode & (0x10 << i)) != 0;
        l.hofs = r.hofs[static_cast<std::size_t>(i)] & 0x3FF;
        l.vofs = r.vofs[static_cast<std::size_t>(i)] & 0x3FF;
    }
    c.mosaic_size = ((r.mosaic >> 4) & 0x0F) + 1;
    c.mosaic_on = r.mosaic & 0x0F;
    c.tm = r.tm & 0x1F;
    c.ts = r.ts & 0x1F;
    c.tmw = r.tmw & 0x1F;
    c.tsw = r.tsw & 0x1F;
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
    for (int i = 0; i < 4; ++i) c.logic[i] = static_cast<std::uint8_t>((r.wbglog >> (2 * i)) & 3);
    c.logic[4] = r.wobjlog & 3;
    c.logic[5] = (r.wobjlog >> 2) & 3;
    c.clip_mode = (r.cgwsel >> 6) & 3;
    c.prevent_mode = (r.cgwsel >> 4) & 3;
    c.add_sub = (r.cgwsel & 0x02) != 0;
    c.direct = (r.cgwsel & 0x01) != 0;
    c.math_on = r.cgadsub & 0x3F;
    c.subtract = (r.cgadsub & 0x80) != 0;
    c.half = (r.cgadsub & 0x40) != 0;
    c.fixed = r.fixed_color & 0x7FFF;
    c.extbg = (r.setini & 0x40) != 0;
    c.overscan = (r.setini & 0x04) != 0;
    c.pseudo_hires = (r.setini & 0x08) != 0;
    c.obj_interlace = (r.setini & 0x02) != 0;
    c.obj_size = (r.obsel >> 5) & 7;
    c.obj_base = static_cast<std::uint16_t>((r.obsel & 7) << 13);
    c.obj_gap = static_cast<std::uint16_t>((((r.obsel >> 3) & 3) + 1) << 12);
    c.obj_rotate = (r.oamaddh & 0x80) != 0;
    // Interne OAM-Adresse nach dem Rücksetzen am Bildende: (Wortadresse << 1); erstes OBJ = (Adresse & 0x1FC) >> 2.
    const int word = r.oamaddl | ((r.oamaddh & 1) << 8);
    c.obj_first = ((word << 1) & 0x1FC) >> 2;
    return c;
}

// Ein Pixel liegt im Fenster w für Ebene layer (mit Umkehrung; links > rechts heißt leeres Fenster).
bool window_pixel(const Cfg& c, int w, int layer, int x) {
    const int l = c.win_left[w], r = c.win_right[w];
    if (c.win_invert[w][layer]) return l > r ? true : (x < l || x > r);
    return l > r ? false : (x >= l && x <= r);
}

// Anzahl der wirksamen Fenster für eine Ebene (0 wenn die Maske für dieses Bild aus ist).
int window_count(const Cfg& c, int layer, bool enabled) {
    return enabled ? static_cast<int>(c.win_active[0][layer]) + static_cast<int>(c.win_active[1][layer]) : 0;
}

bool masked(const Cfg& c, int layer, int count, int x) {
    if (count == 1) return c.win_active[0][layer] ? window_pixel(c, 0, layer, x) : window_pixel(c, 1, layer, x);
    if (count == 2) {
        const bool a = window_pixel(c, 0, layer, x), b = window_pixel(c, 1, layer, x);
        switch (c.logic[layer]) {
            case 0:
                return a || b;
            case 1:
                return a && b;
            case 2:
                return a != b;
            default:
                return a == b;
        }
    }
    return false;
}

struct Line {
    std::array<std::uint16_t, 256> main{}, sub{};
    std::array<std::uint8_t, 256> main_flags{};  // Priorität (Bit 0-3) | kMath
    std::array<std::uint8_t, 256> sub_prio{};
};

struct SpriteLine {
    std::array<std::uint8_t, 256> color{}, pal{};
    std::array<std::uint8_t, 256> prio{};  // 0xFF = kein OBJ
    SpriteLine() { prio.fill(0xFF); }
};

class Renderer {
public:
    explicit Renderer(const PpuState& s) : s_(s) {}
    Image run();

private:
    std::uint16_t vram(std::uint32_t word) const {
        const std::size_t o = static_cast<std::size_t>(word & 0x7FFF) * 2;
        return static_cast<std::uint16_t>(s_.vram[o] | (s_.vram[o + 1] << 8));
    }
    void evaluate_sprites(const Cfg& c, int scanline, SpriteLine& out) const;
    void draw_sprites(const Cfg& c, const SpriteLine& spr, const std::uint8_t (&prio)[4], Line& ln) const;
    void draw_bg(const Cfg& c, int layer, int bpp, int lo, int hi, int pal_base, int scanline, int mosaic_counter,
                 Line& ln) const;
    void draw_mode7(const Cfg& c, const PpuRegs& r, int layer, int lo, int hi, int scanline, int mosaic_counter,
                    Line& ln) const;
    void color_math(const Cfg& c, Line& ln) const;

    const PpuState& s_;
};

void Renderer::evaluate_sprites(const Cfg& c, int scanline, SpriteLine& out) const {
    out.prio.fill(0xFF);
    if (c.blank) return;
    static constexpr std::uint8_t kW[16] = {8, 8, 8, 16, 16, 32, 16, 16, 16, 32, 64, 32, 64, 64, 32, 32};
    static constexpr std::uint8_t kH[16] = {8, 8, 8, 16, 16, 32, 32, 32, 16, 32, 64, 32, 64, 64, 64, 32};
    struct Pos {
        int x, y, w, h;
    };
    auto pos = [&](int i) {
        const int high = s_.oam[static_cast<std::size_t>(0x200 | (i >> 2))] >> ((i << 1) & 6);
        Pos p;
        p.x = static_cast<std::int16_t>(((high & 1) ? 0xFF00 : 0) | s_.oam[static_cast<std::size_t>(i << 2)]);
        p.y = s_.oam[static_cast<std::size_t>((i << 2) + 1)];
        const int size = c.obj_size | ((high & 2) << 2);
        p.w = kW[size];
        p.h = kH[size];
        return p;
    };
    // Auswertung: die ersten 32 OBJ im Bereich, ab dem ersten OBJ (Prioritätsdrehung über $2103).
    int found[32];
    int count = 0;
    int idx = c.obj_rotate ? c.obj_first : 0;
    for (int n = 0; n < 128; ++n, idx = (idx + 1) & 0x7F) {
        const Pos p = pos(idx);
        // OBJ bei X = -256 zählen für Bereich und Zeit mit, werden aber nicht gezeichnet.
        if (p.x != -256 && (p.x + p.w <= 0 || p.x > 255)) continue;
        const int end_y = p.y + (c.obj_interlace ? p.h >> 1 : p.h);
        const bool in = (scanline >= p.y && scanline < end_y) ||
                        (static_cast<std::uint8_t>(end_y) < p.y && scanline < static_cast<std::uint8_t>(end_y));
        if (in && count < 32) found[count++] = idx;
    }
    // Kacheln holen: vom letzten gefundenen OBJ rückwärts, je OBJ von links nach rechts, höchstens 34 Kacheln.
    int tiles = 0;
    for (int k = count - 1; k >= 0 && tiles < 34; --k) {
        const int i = found[k];
        const Pos p = pos(i);
        const int columns = p.w / 8;
        int column_offset = columns;
        if (p.x <= -8 && p.x != -256) column_offset += p.x / 8;  // links verdeckte Kacheln überspringen
        const std::uint8_t tile_byte = s_.oam[static_cast<std::size_t>((i << 2) + 2)];
        const std::uint8_t flags = s_.oam[static_cast<std::size_t>((i << 2) + 3)];
        const bool second_table = (flags & 1) != 0;
        const std::uint8_t palette = (flags >> 1) & 7, priority = (flags >> 4) & 3;
        const bool hflip = (flags & 0x40) != 0, vflip = (flags & 0x80) != 0;
        int y_gap = scanline - p.y;
        if (c.obj_interlace) y_gap <<= 1;  // ungerades Halbbild nicht nachgebaut (kein Zeilensprung)
        int y_offset, row_offset;
        if (vflip) {
            // Rechteckige OBJ: beide Hälften werden getrennt gespiegelt (wie die Hardware).
            const int q = y_gap < p.w ? p.w - 1 - y_gap : p.w * 3 - 1 - y_gap;
            y_offset = q & 7;
            row_offset = q >> 3;
        } else {
            y_offset = y_gap & 7;
            row_offset = y_gap >> 3;
        }
        const int tile_row = (tile_byte >> 4) & 0x0F, tile_col = tile_byte & 0x0F;
        while (tiles < 34) {
            --column_offset;
            ++tiles;
            const int row = (tile_row + row_offset) & 0x0F;
            const int col = hflip ? column_offset : columns - column_offset - 1;
            const int tile = (row << 4) | ((tile_col + col) & 0x0F);
            const std::uint32_t start =
                static_cast<std::uint16_t>(c.obj_base + (tile << 4) + (second_table ? c.obj_gap : 0));
            const std::uint32_t addr = (start + static_cast<std::uint32_t>(y_offset)) & 0x7FFF;
            const int done = columns - column_offset - 1;  // Kacheln dieses OBJ vor dieser
            const int draw_x = p.x + done * 8;
            const std::uint16_t p01 = vram(addr), p23 = vram((addr + 8) & 0x7FFF);
            for (int x = 0; x < 8; ++x) {
                const int px = draw_x + x;
                if (px < 0 || px > 255) continue;
                const int shift = hflip ? x : 7 - x;
                const int color = ((p01 >> shift) & 1) | ((p01 >> (7 + shift)) & 2) | (((p23 >> shift) & 1) << 2) |
                                  (((p23 >> (7 + shift)) & 2) << 2);
                if (!color) continue;
                out.color[static_cast<std::size_t>(px)] = static_cast<std::uint8_t>(color);
                out.prio[static_cast<std::size_t>(px)] = priority;
                out.pal[static_cast<std::size_t>(px)] = palette;
            }
            const int x0 = p.x == -256 ? 0 : p.x;
            const int end_tile_x = x0 + done * 8 + 8;
            if (column_offset == 0 || end_tile_x >= 256) break;  // letzte Kachel oder rechts aus dem Bild
        }
    }
}

void Renderer::draw_sprites(const Cfg& c, const SpriteLine& spr, const std::uint8_t (&prio)[4], Line& ln) const {
    const bool main = (c.tm >> kObj) & 1, sub = (c.ts >> kObj) & 1;
    if (!main && !sub) return;
    const int mc = window_count(c, kObj, (c.tmw >> kObj) & 1), sc = window_count(c, kObj, (c.tsw >> kObj) & 1);
    for (int x = 0; x < 256; ++x) {
        const std::size_t i = static_cast<std::size_t>(x);
        if (spr.prio[i] > 3) continue;
        const std::uint8_t p = prio[spr.prio[i]];
        const std::uint16_t color = s_.cgram[static_cast<std::size_t>(128 + (spr.pal[i] << 4) + spr.color[i])];
        if (main && (ln.main_flags[i] & 0x0F) < p && !masked(c, kObj, mc, x)) {
            ln.main[i] = color;
            // OBJ nehmen nur mit den Paletten 4 bis 7 an der Farbmathematik teil.
            ln.main_flags[i] = static_cast<std::uint8_t>(p | (((c.math_on & 0x10) && spr.pal[i] > 3) ? kMath : 0));
        }
        if (sub && ln.sub_prio[i] < p && !masked(c, kObj, sc, x)) {
            ln.sub[i] = color;
            ln.sub_prio[i] = p;
        }
    }
}

void Renderer::draw_bg(const Cfg& c, int layer, int bpp, int lo, int hi, int pal_base, int scanline, int mosaic_counter,
                       Line& ln) const {
    const bool main = (c.tm >> layer) & 1, sub = (c.ts >> layer) & 1;
    if (!main && !sub) return;
    const int mc = window_count(c, layer, (c.tmw >> layer) & 1), sc = window_count(c, layer, (c.tsw >> layer) & 1);
    const LayerCfg& l = c.bg[layer];
    const bool mosaic_layer = ((c.mosaic_on >> layer) & 1) != 0;
    const bool mosaic_x = mosaic_layer && c.mosaic_size > 1;
    // Mosaik senkrecht: die Zeile vom Anfang des Mosaikblocks.
    const int real_y = static_cast<std::uint16_t>(scanline - (mosaic_layer ? c.mosaic_size - mosaic_counter : 0));
    const bool opt = c.mode == 2 || c.mode == 4 || c.mode == 6;
    const LayerCfg& b3 = c.bg[2];

    struct Tile {
        std::uint16_t map = 0;
        std::uint16_t chr[4] = {};
    } tiles[33];
    std::uint16_t h_off = 0, v_off = 0;  // Offset pro Kachel aus BG3, gilt jeweils für die nächste Spalte
    for (int col = 0; col < 33; ++col) {
        if (opt && col > 0) {
            const int prev = col - 1;
            const int co = (((prev << 3) + (b3.hofs & ~7)) >> 3) & (b3.wide ? 0x3F : 0x1F);
            const int ro = (b3.vofs >> 3) & (b3.tall ? 0x3F : 0x1F);
            h_off = vram(static_cast<std::uint32_t>(b3.tilemap + co + (ro << 5)));
            if (c.mode != 4) {
                const int to = co + (ro << 5);
                v_off = vram(static_cast<std::uint32_t>(b3.tilemap + ((to + 0x20) & (b3.tall ? 0x7FF : 0x3FF))));
            }
        }
        std::uint16_t vs = l.vofs, hs = l.hofs;
        if (h_off || v_off) {
            const std::uint16_t enable = layer == 0 ? 0x2000 : 0x4000;
            if (c.mode == 4) {
                if (!(h_off & 0x8000) && (h_off & enable)) hs = static_cast<std::uint16_t>((hs & 7) | (h_off & 0x3F8));
                if ((h_off & 0x8000) && (h_off & enable)) vs = h_off & 0x3FF;
            } else {
                if (h_off & enable) hs = static_cast<std::uint16_t>((hs & 7) | (h_off & 0x3F8));
                if (v_off & enable) vs = v_off & 0x3FF;
            }
        }
        const int yy = real_y + vs;
        const int row = (yy >> (l.large ? 4 : 3)) & 0xFFFF;
        const int v_screen = l.tall ? ((row & 0x20) << (l.wide ? 6 : 5)) : 0;
        int column = col + (hs >> 3);
        if (l.large) column >>= 1;
        const int addr =
            l.tilemap + v_screen + ((row & 0x1F) << 5) + (column & 0x1F) + (l.wide ? (column & 0x20) << 5 : 0);
        Tile& t = tiles[col];
        t.map = vram(static_cast<std::uint32_t>(addr));
        const bool vflip = (t.map & 0x8000) != 0, hflip = (t.map & 0x4000) != 0;
        int tile = t.map & 0x3FF;
        if (l.large) {
            const bool second = (((col << 3) + l.hofs) & 8) != 0;  // rechte Hälfte, mit dem Scrollwert ohne Offset
            tile = (tile + ((yy & 8) ? (vflip ? 0 : 16) : (vflip ? 16 : 0)) +
                    (second ? (hflip ? 0 : 1) : (hflip ? 1 : 0))) &
                   0x3FF;
        }
        const std::uint16_t start = static_cast<std::uint16_t>(l.chr + tile * 4 * bpp);
        const int y_in = vflip ? 7 - (yy & 7) : (yy & 7);
        for (int plane = 0; plane < bpp / 2; ++plane)
            t.chr[plane] = vram(static_cast<std::uint32_t>(start + y_in + (plane << 3)));
    }

    int mosaic_count = 0;
    int keep_color = 0, keep_pal = 0, keep_prio = 0;
    const std::uint8_t math = ((c.math_on >> layer) & 1) ? kMath : 0;
    for (int x = 0; x < 256; ++x) {
        const Tile& t = tiles[(x + (l.hofs & 7)) >> 3];
        const bool hflip = (t.map & 0x4000) != 0;
        const int xo = (x + l.hofs) & 7;
        const int shift = hflip ? xo : 7 - xo;
        int color = 0;
        for (int plane = 0; plane < bpp / 2; ++plane) {
            color |= ((t.chr[plane] >> shift) & 1) << (2 * plane);
            color |= ((t.chr[plane] >> (7 + shift)) & 2) << (2 * plane);
        }
        int pal = (t.map >> 10) & 7;
        int prio = (t.map & 0x2000) ? hi : lo;
        if (mosaic_x) {
            if (mosaic_count == 0) {
                keep_color = color;
                keep_pal = pal;
                keep_prio = prio;
            } else {
                color = keep_color;
                pal = keep_pal;
                prio = keep_prio;
            }
            if (++mosaic_count == c.mosaic_size) mosaic_count = 0;
        }
        if (!color) continue;
        std::uint16_t rgb;
        if (bpp == 8 && c.direct) {
            rgb = static_cast<std::uint16_t>(((((color & 0x07) << 1) | (pal & 1)) << 1) |
                                             (((color & 0x38) | ((pal & 2) << 1)) << 4) |
                                             (((color & 0xC0) | ((pal & 4) << 3)) << 7));
        } else if (bpp == 8) {
            rgb = s_.cgram[static_cast<std::size_t>((pal_base + color) & 0xFF)];
        } else {
            rgb = s_.cgram[static_cast<std::size_t>((pal_base + pal * (1 << bpp) + color) & 0xFF)];
        }
        const std::size_t i = static_cast<std::size_t>(x);
        if (main && (ln.main_flags[i] & 0x0F) < prio && !masked(c, layer, mc, x)) {
            ln.main[i] = rgb;
            ln.main_flags[i] = static_cast<std::uint8_t>(prio | math);
        }
        if (sub && ln.sub_prio[i] < prio && !masked(c, layer, sc, x)) {
            ln.sub[i] = rgb;
            ln.sub_prio[i] = static_cast<std::uint8_t>(prio);
        }
    }
}

void Renderer::draw_mode7(const Cfg& c, const PpuRegs& r, int layer, int lo, int hi, int scanline, int mosaic_counter,
                          Line& ln) const {
    const bool main = (c.tm >> layer) & 1, sub = (c.ts >> layer) & 1;
    if (!main && !sub) return;
    const int mc = window_count(c, layer, (c.tmw >> layer) & 1), sc = window_count(c, layer, (c.tsw >> layer) & 1);
    auto sext13 = [](int v) { return ((v & 0x1FFF) ^ 0x1000) - 0x1000; };
    auto clip = [](int v) { return (v & 0x2000) ? (v | ~0x3FF) : (v & 0x3FF); };
    const bool large_map = (r.m7sel & 0x80) != 0, fill_tile0 = (r.m7sel & 0x40) != 0;
    const bool hmirror = (r.m7sel & 0x01) != 0, vmirror = (r.m7sel & 0x02) != 0;
    const int hscroll = sext13(r.m7hofs), vscroll = sext13(r.m7vofs);
    const int cx = sext13(r.m7x), cy = sext13(r.m7y);
    const bool mosaic = ((c.mosaic_on >> layer) & 1) && c.mosaic_size > 1;
    int real_y = static_cast<std::uint16_t>(vmirror ? 255 - scanline : scanline);
    if (mosaic) real_y = static_cast<std::uint16_t>(real_y - (c.mosaic_size - mosaic_counter));
    // In 64 Bit gerechnet: mit Mosaik läuft real_y auf bis zu 0xFFFF, dann passt b * real_y nicht mehr in int (UB).
    // Die Lage nimmt die unteren 32 Bit vorzeichenbehaftet (wrap32), also denselben Umlauf wie die Rechnung in int.
    const std::int64_t a = r.m7a, b = r.m7b, cc = r.m7c, d = r.m7d;
    std::int64_t xv =
        ((a * clip(hscroll - cx)) & ~63) + ((b * real_y) & ~63) + ((b * clip(vscroll - cy)) & ~63) + (cx << 8);
    std::int64_t yv =
        ((cc * clip(hscroll - cx)) & ~63) + ((d * real_y) & ~63) + ((d * clip(vscroll - cy)) & ~63) + (cy << 8);
    std::int64_t xs = a, ys = cc;
    auto wrap32 = [](std::int64_t v) { return static_cast<std::int32_t>(static_cast<std::uint32_t>(v)); };
    if (hmirror) {
        xv += xs * 255;
        yv += ys * 255;
        xs = -xs;
        ys = -ys;
    }
    int mosaic_count = 0, keep_color = 0, keep_prio = 0;
    const std::uint8_t math = ((c.math_on >> layer) & 1) ? kMath : 0;
    for (int x = 0; x < 256; ++x, xv += xs, yv += ys) {
        int xo = wrap32(xv) >> 8, yo = wrap32(yv) >> 8;
        int tile;
        if (!large_map) {
            xo &= 0x3FF;
            yo &= 0x3FF;
            tile = vram(static_cast<std::uint32_t>(((yo & ~7) << 4) | (xo >> 3))) & 0xFF;
        } else if (xo < 0 || xo > 0x3FF || yo < 0 || yo > 0x3FF) {
            if (!fill_tile0) continue;
            tile = 0;
        } else {
            tile = vram(static_cast<std::uint32_t>(((yo & ~7) << 4) | (xo >> 3))) & 0xFF;
        }
        const int pixel = vram(static_cast<std::uint32_t>((tile << 6) + ((yo & 7) << 3) + (xo & 7))) >> 8;
        int color, prio;
        if (layer == 1) {  // EXTBG: Bit 7 ist die Priorität
            prio = (pixel & 0x80) ? hi : lo;
            color = pixel & 0x7F;
        } else {
            prio = lo;
            color = pixel;
        }
        if (mosaic) {
            if (mosaic_count == 0) {
                keep_color = color;
                keep_prio = prio;
            } else {
                color = keep_color;
                prio = keep_prio;
            }
            if (++mosaic_count == c.mosaic_size) mosaic_count = 0;
        }
        if (!color) continue;
        const std::uint16_t rgb =
            (c.direct && layer == 0)
                ? static_cast<std::uint16_t>(((color & 0x07) << 2) | ((color & 0x38) << 4) | ((color & 0xC0) << 7))
                : s_.cgram[static_cast<std::size_t>(color)];
        const std::size_t i = static_cast<std::size_t>(x);
        if (main && (ln.main_flags[i] & 0x0F) < prio && !masked(c, layer, mc, x)) {
            ln.main[i] = rgb;
            ln.main_flags[i] = static_cast<std::uint8_t>(prio | math);
        }
        if (sub && ln.sub_prio[i] < prio && !masked(c, layer, sc, x)) {
            ln.sub[i] = rgb;
            ln.sub_prio[i] = static_cast<std::uint8_t>(prio);
        }
    }
}

void Renderer::color_math(const Cfg& c, Line& ln) const {
    const int wc = static_cast<int>(c.win_active[0][kColorWindow]) + static_cast<int>(c.win_active[1][kColorWindow]);
    for (int x = 0; x < 256; ++x) {
        const std::size_t i = static_cast<std::size_t>(x);
        const bool inside = masked(c, kColorWindow, wc, x);
        std::uint16_t& a = ln.main[i];
        int half = c.half ? 1 : 0;
        // Hauptbild auf Schwarz (beim Clip über das Fenster entfällt das Halbieren, bei "immer" nicht).
        if ((c.clip_mode == 1 && !inside) || (c.clip_mode == 2 && inside)) {
            a = 0;
            half = 0;
        } else if (c.clip_mode == 3) {
            a = 0;
        }
        if (!(ln.main_flags[i] & kMath)) continue;
        if ((c.prevent_mode == 1 && !inside) || (c.prevent_mode == 2 && inside) || c.prevent_mode == 3) continue;
        std::uint16_t other;
        if (c.add_sub) {
            if (ln.sub_prio[i] > 0) {
                other = ln.sub[i];
            } else {
                other = c.fixed;  // Nebenbild leer: feste Farbe, ohne Halbieren
                half = 0;
            }
        } else {
            other = c.fixed;
        }
        int rgb[3];
        for (int k = 0; k < 3; ++k) {
            const int pa = (a >> (5 * k)) & 31, pb = (other >> (5 * k)) & 31;
            rgb[k] = c.subtract ? std::max(pa - pb, 0) >> half : std::min((pa + pb) >> half, 31);
        }
        a = static_cast<std::uint16_t>(rgb[0] | (rgb[1] << 5) | (rgb[2] << 10));
    }
}

Image Renderer::run() {
    const Cfg first = decode(s_.regs);
    const int height = first.overscan ? kPpuHeightOverscan : kPpuHeight;
    Image img(kPpuWidth, height, 0xFF000000u);

    // Register je Zeile: s_.regs am Bildanfang, ab lines[k].line die Werte daraus.
    std::size_t next = 0;
    const PpuRegs* regs = &s_.regs;
    auto regs_for = [&](int row) {
        while (next < s_.lines.size() && s_.lines[next].line <= row) regs = &s_.lines[next++].regs;
        return regs;
    };

    // Scanline 0: OBJ für Zeile 0 auswerten, Mosaikzähler setzen und einmal weiterzählen (wie am Ende jeder Zeile).
    const PpuRegs* cur = regs_for(0);
    Cfg c = decode(*cur);
    SpriteLine spr;
    evaluate_sprites(decode(s_.regs), 0, spr);
    auto mosaic_step = [](int& counter, const Cfg& cfg) {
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
            Line ln;
            switch (c.mode) {
                case 0: {
                    static constexpr std::uint8_t p[4] = {3, 6, 9, 12};
                    draw_sprites(c, spr, p, ln);
                    draw_bg(c, 0, 2, 8, 11, 0, scanline, mosaic, ln);
                    draw_bg(c, 1, 2, 7, 10, 32, scanline, mosaic, ln);
                    draw_bg(c, 2, 2, 2, 5, 64, scanline, mosaic, ln);
                    draw_bg(c, 3, 2, 1, 4, 96, scanline, mosaic, ln);
                    break;
                }
                case 1: {
                    static constexpr std::uint8_t p[4] = {2, 4, 7, 10};
                    draw_sprites(c, spr, p, ln);
                    draw_bg(c, 0, 4, 6, 9, 0, scanline, mosaic, ln);
                    draw_bg(c, 1, 4, 5, 8, 0, scanline, mosaic, ln);
                    draw_bg(c, 2, 2, 1, c.bg3_high ? 11 : 3, 0, scanline, mosaic, ln);
                    break;
                }
                case 2: {
                    static constexpr std::uint8_t p[4] = {2, 4, 6, 8};
                    draw_sprites(c, spr, p, ln);
                    draw_bg(c, 0, 4, 3, 7, 0, scanline, mosaic, ln);
                    draw_bg(c, 1, 4, 1, 5, 0, scanline, mosaic, ln);
                    break;
                }
                case 3: {
                    static constexpr std::uint8_t p[4] = {2, 4, 6, 8};
                    draw_sprites(c, spr, p, ln);
                    draw_bg(c, 0, 8, 3, 7, 0, scanline, mosaic, ln);
                    draw_bg(c, 1, 4, 1, 5, 0, scanline, mosaic, ln);
                    break;
                }
                case 4: {
                    static constexpr std::uint8_t p[4] = {2, 4, 6, 8};
                    draw_sprites(c, spr, p, ln);
                    draw_bg(c, 0, 8, 3, 7, 0, scanline, mosaic, ln);
                    draw_bg(c, 1, 2, 1, 5, 0, scanline, mosaic, ln);
                    break;
                }
                default: {  // 7
                    static constexpr std::uint8_t p[4] = {2, 4, 6, 7};
                    draw_sprites(c, spr, p, ln);
                    draw_mode7(c, *cur, 0, 3, 3, scanline, mosaic, ln);
                    if (c.extbg) draw_mode7(c, *cur, 1, 1, 5, scanline, mosaic, ln);
                    break;
                }
            }
            // Hintergrundfarbe: CGRAM 0, wo Haupt- oder Nebenbild leer ist.
            for (std::size_t i = 0; i < 256; ++i) {
                if ((ln.main_flags[i] & 0x0F) == 0) {
                    ln.main[i] = s_.cgram[0];
                    ln.main_flags[i] = (c.math_on & 0x20) ? kMath : 0;
                }
                if (ln.sub_prio[i] == 0) ln.sub[i] = s_.cgram[0];
            }
            color_math(c, ln);
            for (int x = 0; x < 256; ++x) {
                std::uint16_t p = ln.main[static_cast<std::size_t>(x)];
                if (c.brightness != 15) {
                    const int rr = (p & 31) * c.brightness / 15, gg = ((p >> 5) & 31) * c.brightness / 15,
                              bb = ((p >> 10) & 31) * c.brightness / 15;
                    p = static_cast<std::uint16_t>(rr | (gg << 5) | (bb << 10));
                }
                img.at(x, row) = ppu_color(p);
            }
        }
        // Ende der Zeile: OBJ der nächsten Zeile mit den Registern dieser Zeile auswerten, dann die Änderungen der
        // nächsten Zeile übernehmen (HDMA schreibt in der Austastlücke davor) und den Mosaikzähler weiterzählen.
        evaluate_sprites(c, scanline, spr);
        if (row + 1 < height) {
            cur = regs_for(row + 1);
            const Cfg n = decode(*cur);
            if (!c.mosaic_on && n.mosaic_on) mosaic = n.mosaic_size + 1;
            mosaic_step(mosaic, n);
            c = n;
        }
    }
    return img;
}

}  // namespace

std::uint32_t ppu_color(std::uint16_t c) {
    const unsigned r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    return 0xFF000000u | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
}

Image render(const PpuState& state) {
    return Renderer(state).run();
}

}  // namespace evermore

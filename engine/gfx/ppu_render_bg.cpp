// BG-Ebenen des Renderers: Modes 0 bis 4 (Kacheln, Scrollen, Offset pro Kachel, Direktfarbe, Mosaik) und Mode 7.
#include <cstdint>

#include "gfx/ppu_render_internal.h"

namespace evermore::ppu_internal {
namespace {

// Mosaik waagerecht: innerhalb eines Blocks gilt das erste Pixel (Farbe, Palette, Priorität).
struct MosaicHold {
    int count = 0;
    int color = 0, pal = 0, prio = 0;

    void apply(int size, int& c, int& p, int& pr) {
        if (count == 0) {
            color = c;
            pal = p;
            prio = pr;
        } else {
            c = color;
            p = pal;
            pr = prio;
        }
        if (++count == size) count = 0;
    }
};

// Direktfarbe mit 8 bpp: Farbe BBGGGRRR plus die Palettenbits als unterste Bits je Kanal.
std::uint16_t direct_color(int color, int pal) {
    return static_cast<std::uint16_t>(((((color & 0x07) << 1) | (pal & 1)) << 1) |
                                      (((color & 0x38) | ((pal & 2) << 1)) << 4) |
                                      (((color & 0xC0) | ((pal & 4) << 3)) << 7));
}

// Offset per tile: bit 13 enables it for BG1, bit 14 for BG2. In Mode 4 one word holds either direction (bit 15).
void apply_tile_offset(int mode, int layer, std::uint16_t h_off, std::uint16_t v_off, std::uint16_t& hs,
                       std::uint16_t& vs) {
    if (!h_off && !v_off) return;
    const std::uint16_t enable = layer == 0 ? 0x2000 : 0x4000;
    if (mode == 4) {
        if (!(h_off & 0x8000) && (h_off & enable)) hs = static_cast<std::uint16_t>((hs & 7) | (h_off & 0x3F8));
        if ((h_off & 0x8000) && (h_off & enable)) vs = h_off & 0x3FF;
    } else {
        if (h_off & enable) hs = static_cast<std::uint16_t>((hs & 7) | (h_off & 0x3F8));
        if (v_off & enable) vs = v_off & 0x3FF;
    }
}

}  // namespace

// Die 33 Kacheln (Tilemap-Wort und Bitebenen der Zeile), die eine Zeile von BG layer anschneidet; in Mode 2, 4 und 6
// mit dem Offset pro Kachel aus BG3.
void PpuRenderer::fetch_bg_tiles(const PpuLineConfig& c, int layer, int bpp, int real_y, BgTile (&tiles)[33]) const {
    const PpuLayerConfig& l = c.bg[layer];
    const bool opt = c.mode == 2 || c.mode == 4 || c.mode == 6;
    std::uint16_t h_off = 0, v_off = 0;  // Offset pro Kachel aus BG3, gilt jeweils für die nächste Spalte
    for (int col = 0; col < 33; ++col) {
        if (opt && col > 0) read_tile_offset(c, col - 1, h_off, v_off);
        std::uint16_t vs = l.vofs, hs = l.hofs;
        apply_tile_offset(c.mode, layer, h_off, v_off, hs, vs);
        fetch_bg_tile(l, bpp, col, real_y + vs, hs, tiles[col]);
    }
}

// The BG3 tilemap words that shift the column after `prev`; Mode 4 reads only the first.
void PpuRenderer::read_tile_offset(const PpuLineConfig& c, int prev, std::uint16_t& h_off, std::uint16_t& v_off) const {
    const PpuLayerConfig& b3 = c.bg[2];
    const int co = (((prev << 3) + (b3.hofs & ~7)) >> 3) & (b3.wide ? 0x3F : 0x1F);
    const int ro = (b3.vofs >> 3) & (b3.tall ? 0x3F : 0x1F);
    h_off = vram(static_cast<std::uint32_t>(b3.tilemap + co + (ro << 5)));
    if (c.mode != 4) {
        const int to = co + (ro << 5);
        v_off = vram(static_cast<std::uint32_t>(b3.tilemap + ((to + 0x20) & (b3.tall ? 0x7FF : 0x3FF))));
    }
}

// Tilemap word and bitplanes of column col in layer row yy, scrolled by hs.
void PpuRenderer::fetch_bg_tile(const PpuLayerConfig& l, int bpp, int col, int yy, std::uint16_t hs, BgTile& t) const {
    const int row = (yy >> (l.large ? 4 : 3)) & 0xFFFF;
    const int v_screen = l.tall ? ((row & 0x20) << (l.wide ? 6 : 5)) : 0;
    int column = col + (hs >> 3);
    if (l.large) column >>= 1;
    const int addr = l.tilemap + v_screen + ((row & 0x1F) << 5) + (column & 0x1F) + (l.wide ? (column & 0x20) << 5 : 0);
    t.map = vram(static_cast<std::uint32_t>(addr));
    const bool vflip = (t.map & 0x8000) != 0, hflip = (t.map & 0x4000) != 0;
    int tile = t.map & 0x3FF;
    if (l.large) {
        const bool second = (((col << 3) + l.hofs) & 8) != 0;  // rechte Hälfte, mit dem Scrollwert ohne Offset
        tile =
            (tile + ((yy & 8) ? (vflip ? 0 : 16) : (vflip ? 16 : 0)) + (second ? (hflip ? 0 : 1) : (hflip ? 1 : 0))) &
            0x3FF;
    }
    const std::uint16_t start = static_cast<std::uint16_t>(l.chr + tile * 4 * bpp);
    const int y_in = vflip ? 7 - (yy & 7) : (yy & 7);
    for (int plane = 0; plane < bpp / 2; ++plane)
        t.chr[plane] = vram(static_cast<std::uint32_t>(start + y_in + (plane << 3)));
}

void PpuRenderer::draw_bg(const PpuLineConfig& c, int layer, int bpp, int lo, int hi, int pal_base, int scanline,
                          int mosaic_counter, PpuLinePixels& ln) const {
    const PpuLayerTarget target = layer_target(c, layer);
    if (!target.main && !target.sub) return;
    const PpuLayerConfig& l = c.bg[layer];
    const bool mosaic_layer = ((c.mosaic_on >> layer) & 1) != 0;
    const bool mosaic_x = mosaic_layer && c.mosaic_size > 1;
    // Mosaik senkrecht: die Zeile vom Anfang des Mosaikblocks.
    const int real_y = static_cast<std::uint16_t>(scanline - (mosaic_layer ? c.mosaic_size - mosaic_counter : 0));
    BgTile tiles[33];
    fetch_bg_tiles(c, layer, bpp, real_y, tiles);

    MosaicHold hold;
    for (int x = 0; x < kLineWidth; ++x) {
        const BgTile& t = tiles[(x + (l.hofs & 7)) >> 3];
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
        if (mosaic_x) hold.apply(c.mosaic_size, color, pal, prio);
        if (!color) continue;
        std::uint16_t rgb;
        if (bpp == 8 && c.direct) {
            rgb = direct_color(color, pal);
        } else if (bpp == 8) {
            rgb = s_.cgram[static_cast<std::size_t>((pal_base + color) & 0xFF)];
        } else {
            rgb = s_.cgram[static_cast<std::size_t>((pal_base + pal * (1 << bpp) + color) & 0xFF)];
        }
        plot(c, target, x, rgb, prio, ln);
    }
}

void PpuRenderer::draw_mode7(const PpuLineConfig& c, const PpuRegs& r, int layer, int lo, int hi, int scanline,
                             int mosaic_counter, PpuLinePixels& ln) const {
    const PpuLayerTarget target = layer_target(c, layer);
    if (!target.main && !target.sub) return;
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
    xv += xs * mode7_shift_;
    yv += ys * mode7_shift_;
    MosaicHold hold;
    for (int x = 0; x < kLineWidth; ++x, xv += xs, yv += ys) {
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
        // EXTBG (layer 1): Bit 7 ist die Priorität.
        int color = layer == 1 ? pixel & 0x7F : pixel;
        int prio = layer == 1 && (pixel & 0x80) ? hi : lo;
        int unused_pal = 0;
        if (mosaic) hold.apply(c.mosaic_size, color, unused_pal, prio);
        if (!color) continue;
        const std::uint16_t rgb =
            (c.direct && layer == 0)
                ? static_cast<std::uint16_t>(((color & 0x07) << 2) | ((color & 0x38) << 4) | ((color & 0xC0) << 7))
                : s_.cgram[static_cast<std::size_t>(color)];
        plot(c, target, x, rgb, prio, ln);
    }
}

}  // namespace evermore::ppu_internal

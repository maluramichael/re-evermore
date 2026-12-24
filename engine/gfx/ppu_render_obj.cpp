// OBJ des Renderers: Auswertung in der Vorzeile (Bereich, Zeit) und Zeichnen ins Haupt- und Nebenbild.
#include "gfx/ppu_render_internal.h"

namespace evermore {
namespace ppu_internal {
namespace {

// Größen nach OBSEL Bit 5-7 (klein) und mit dem Größenbit aus der OAM-Tabelle (+8).
constexpr std::uint8_t kObjWidth[16] = {8, 8, 8, 16, 16, 32, 16, 16, 16, 32, 64, 32, 64, 64, 32, 32};
constexpr std::uint8_t kObjHeight[16] = {8, 8, 8, 16, 16, 32, 32, 32, 16, 32, 64, 32, 64, 64, 64, 32};
constexpr int kMaxObjInRange = 32;
constexpr int kMaxObjTiles = 34;

struct SpritePos {
    int x, y, w, h;
};

SpritePos sprite_pos(const PpuState& s, const PpuLineConfig& c, int i) {
    const int high = s.oam[static_cast<std::size_t>(0x200 | (i >> 2))] >> ((i << 1) & 6);
    SpritePos p;
    // i < 128 (OAM).
    // NOLINTBEGIN(bugprone-misplaced-widening-cast)
    p.x = static_cast<std::int16_t>(((high & 1) ? 0xFF00 : 0) | s.oam[static_cast<std::size_t>(i << 2)]);
    p.y = s.oam[static_cast<std::size_t>((i << 2) + 1)];
    // NOLINTEND(bugprone-misplaced-widening-cast)
    const int size = c.obj_size | ((high & 2) << 2);
    p.w = kObjWidth[size];
    p.h = kObjHeight[size];
    return p;
}

}  // namespace

void PpuRenderer::evaluate_sprites(const PpuLineConfig& c, int scanline, PpuSpriteLine& out) const {
    out.prio.fill(0xFF);
    if (c.blank) return;
    // Auswertung: die ersten 32 OBJ im Bereich, ab dem ersten OBJ (Prioritätsdrehung über $2103).
    int found[kMaxObjInRange];
    int count = 0;
    int idx = c.obj_rotate ? c.obj_first : 0;
    for (int n = 0; n < 128; ++n, idx = (idx + 1) & 0x7F) {
        const SpritePos p = sprite_pos(s_, c, idx);
        // OBJ bei X = -256 zählen für Bereich und Zeit mit, werden aber nicht gezeichnet.
        if (p.x != -256 && (p.x + p.w <= 0 || p.x > 255)) continue;
        const int end_y = p.y + (c.obj_interlace ? p.h >> 1 : p.h);
        const bool in = (scanline >= p.y && scanline < end_y) ||
                        (static_cast<std::uint8_t>(end_y) < p.y && scanline < static_cast<std::uint8_t>(end_y));
        if (in && count < kMaxObjInRange) found[count++] = idx;
    }
    // Kacheln holen: vom letzten gefundenen OBJ rückwärts, je OBJ von links nach rechts, höchstens 34 Kacheln.
    int tiles = 0;
    for (int k = count - 1; k >= 0 && tiles < kMaxObjTiles; --k) fetch_sprite_tiles(c, found[k], scanline, tiles, out);
}

// Holt die Kacheln eines OBJ in dieser Zeile und zählt sie in tiles mit (höchstens kMaxObjTiles je Zeile).
void PpuRenderer::fetch_sprite_tiles(const PpuLineConfig& c, int i, int scanline, int& tiles,
                                     PpuSpriteLine& out) const {
    const SpritePos p = sprite_pos(s_, c, i);
    const int columns = p.w / 8;
    int column_offset = columns;
    if (p.x <= -8 && p.x != -256) column_offset += p.x / 8;  // links verdeckte Kacheln überspringen
    // i < 128 (OAM).
    // NOLINTBEGIN(bugprone-misplaced-widening-cast)
    const std::uint8_t tile_byte = s_.oam[static_cast<std::size_t>((i << 2) + 2)];
    const std::uint8_t flags = s_.oam[static_cast<std::size_t>((i << 2) + 3)];
    // NOLINTEND(bugprone-misplaced-widening-cast)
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
    while (tiles < kMaxObjTiles) {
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

void PpuRenderer::draw_sprites(const PpuLineConfig& c, const PpuSpriteLine& spr, const std::uint8_t (&prio)[4],
                               PpuLinePixels& ln) const {
    PpuLayerTarget t = layer_target(c, kObjLayer);
    if (!t.main && !t.sub) return;
    for (int x = 0; x < kLineWidth; ++x) {
        const std::size_t i = static_cast<std::size_t>(x);
        if (spr.prio[i] > 3) continue;
        const std::uint16_t color = s_.cgram[static_cast<std::size_t>(128 + (spr.pal[i] << 4) + spr.color[i])];
        // OBJ nehmen nur mit den Paletten 4 bis 7 an der Farbmathematik teil.
        t.math = ((c.math_on & 0x10) && spr.pal[i] > 3) ? kMathFlag : 0;
        plot(c, t, x, color, prio[spr.prio[i]], ln);
    }
}

}  // namespace ppu_internal
}  // namespace evermore

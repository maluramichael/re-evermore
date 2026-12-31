#pragma once
// Innenleben des Software-Renderers (gfx/ppu_render.h), geteilt auf ppu_render.cpp (Register, Zeilenablauf),
// ppu_render_bg.cpp (BG-Ebenen, Mode 7), ppu_render_obj.cpp (OBJ) und ppu_render_math.cpp (Farbmathematik).
// Nur für diese Dateien; alles liegt in evermore::ppu_internal.
//
// Ablauf je Bildzeile (Zeile r = Scanline r + 1), wie die PPU und wie Mesen 2.1.1 (Core/SNES/SnesPpu.cpp, nur das
// Verhalten nachgebaut, kein Code übernommen):
//   1. OBJ der Zeile: in der Vorzeile ausgewertet (höchstens 32 im Bereich, höchstens 34 Kacheln geholt, die
//      Kacheln vom letzten gefundenen OBJ rückwärts; bei mehr als 34 fallen die der niedrigsten OAM-Nummern weg).
//   2. Haupt- und Nebenbild: OBJ und BG-Ebenen mit festen Prioritätsstufen je Modus, die höchste Stufe gewinnt;
//      Fenster blenden je Ebene aus, Rest ist Hintergrundfarbe (Haupt: CGRAM 0, Neben: feste Farbe).
//   3. Farbmathematik (Clip auf Schwarz, Verhindern, Addieren/Subtrahieren, Halbieren), dann Helligkeit.
#include <array>
#include <cstdint>

#include "gfx/image.h"
#include "gfx/ppu.h"

namespace evermore::ppu_internal {

constexpr std::uint8_t kMathFlag = 0x80;  // Pixel darf an der Farbmathematik teilnehmen (Hauptbild)
constexpr std::uint8_t kPrioMask = 0x0F;  // Prioritätsstufe in main_flags
constexpr int kLineWidth = kSnesWidth;

// Ebenen in der Reihenfolge der Bits von TM/TS/TMW/TSW und der Fenstermasken: BG1 bis BG4 sind 0 bis 3.
constexpr int kObjLayer = 4;
constexpr int kColorLayer = 5;  // das Farbfenster (nur Fenstermaske, keine Ebene)
constexpr int kWindowLayers = 6;

// Verknüpfung zweier Fenster für eine Ebene ($212A/$212B, je 2 Bit).
enum class WindowLogic : std::uint8_t { Or, And, Xor, Xnor };

// Wo Clip auf Schwarz und Verhindern der Farbmathematik wirken ($2130 Bit 6-7 und 4-5).
enum class MathRegion : std::uint8_t { Never, OutsideWindow, InsideWindow, Always };

struct PpuLayerConfig {
    std::uint16_t tilemap = 0, chr = 0, hofs = 0, vofs = 0;  // Wortadressen, Scrollwerte 10 Bit
    bool wide = false, tall = false, large = false;
};

// Register einer Zeile, ausgepackt.
struct PpuLineConfig {
    bool blank = true;
    int brightness = 0;
    int mode = 0;
    bool bg3_high = false;
    PpuLayerConfig bg[4];
    int mosaic_size = 1;
    std::uint8_t mosaic_on = 0;
    std::uint8_t tm = 0, ts = 0, tmw = 0, tsw = 0;
    bool win_active[2][kWindowLayers] = {}, win_invert[2][kWindowLayers] = {};
    int win_left[2] = {}, win_right[2] = {};
    WindowLogic logic[kWindowLayers] = {};
    MathRegion clip = MathRegion::Never, prevent = MathRegion::Never;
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

PpuLineConfig decode_line_config(const PpuRegs& r);

// Ein Pixel liegt im Fenster w für Ebene layer (mit Umkehrung; links > rechts heißt leeres Fenster).
inline bool window_pixel(const PpuLineConfig& c, int w, int layer, int x) {
    const int l = c.win_left[w], r = c.win_right[w];
    if (c.win_invert[w][layer]) return l > r ? true : (x < l || x > r);
    return l > r ? false : (x >= l && x <= r);
}

// Anzahl der wirksamen Fenster für eine Ebene (0 wenn die Maske für dieses Bild aus ist).
inline int window_count(const PpuLineConfig& c, int layer, bool enabled) {
    return enabled ? static_cast<int>(c.win_active[0][layer]) + static_cast<int>(c.win_active[1][layer]) : 0;
}

inline bool masked(const PpuLineConfig& c, int layer, int count, int x) {
    if (count == 1) return c.win_active[0][layer] ? window_pixel(c, 0, layer, x) : window_pixel(c, 1, layer, x);
    if (count == 2) {
        const bool a = window_pixel(c, 0, layer, x), b = window_pixel(c, 1, layer, x);
        switch (c.logic[layer]) {
            case WindowLogic::Or:
                return a || b;
            case WindowLogic::And:
                return a && b;
            case WindowLogic::Xor:
                return a != b;
            case WindowLogic::Xnor:
                return a == b;
        }
    }
    return false;
}

// Haupt- und Nebenbild einer Zeile in BGR555.
struct PpuLinePixels {
    std::array<std::uint16_t, kLineWidth> main{}, sub{};
    std::array<std::uint8_t, kLineWidth> main_flags{};  // Priorität (kPrioMask) | kMathFlag
    std::array<std::uint8_t, kLineWidth> sub_prio{};
};

// Wohin eine Ebene in dieser Zeile zeichnet: Haupt- und Nebenbild an/aus und die Fensterzahl je Bild.
struct PpuLayerTarget {
    bool main = false, sub = false;
    int main_windows = 0, sub_windows = 0;
    int layer = 0;
    std::uint8_t math = 0;  // kMathFlag, wenn die Ebene an der Farbmathematik teilnimmt
};

PpuLayerTarget layer_target(const PpuLineConfig& c, int layer);

// Setzt ein Pixel ins Haupt- und Nebenbild, wenn seine Priorität höher ist und kein Fenster es ausblendet.
inline void plot(const PpuLineConfig& c, const PpuLayerTarget& t, int x, std::uint16_t rgb, int prio,
                 PpuLinePixels& ln) {
    const std::size_t i = static_cast<std::size_t>(x);
    if (t.main && (ln.main_flags[i] & kPrioMask) < prio && !masked(c, t.layer, t.main_windows, x)) {
        ln.main[i] = rgb;
        ln.main_flags[i] = static_cast<std::uint8_t>(prio | t.math);
    }
    if (t.sub && ln.sub_prio[i] < prio && !masked(c, t.layer, t.sub_windows, x)) {
        ln.sub[i] = rgb;
        ln.sub_prio[i] = static_cast<std::uint8_t>(prio);
    }
}

// OBJ-Pixel einer Zeile (Farbe, Palette, Priorität 0-3; 0xFF = kein OBJ).
struct PpuSpriteLine {
    std::array<std::uint8_t, kLineWidth> color{}, pal{};
    std::array<std::uint8_t, kLineWidth> prio{};
    PpuSpriteLine() { prio.fill(0xFF); }
};

// Horizontal and vertical scroll values of a BG layer, or the offset words for one tile column.
struct BgScroll {
    std::uint16_t h = 0, v = 0;
};

class PpuRenderer {
public:
    PpuRenderer(const PpuState& s, std::uint8_t hidden, int mode7_shift)
        : s_(s), hidden_(hidden), mode7_shift_(mode7_shift) {}
    Image run();

private:
    std::uint16_t vram(std::uint32_t word) const {
        const std::size_t o = static_cast<std::size_t>(word & 0x7FFF) * 2;
        return static_cast<std::uint16_t>(s_.vram[o] | (s_.vram[o + 1] << 8));
    }

    // ppu_render.cpp
    void draw_layers(const PpuLineConfig& c, const PpuRegs& r, const PpuSpriteLine& spr, int scanline,
                     int mosaic_counter, PpuLinePixels& ln) const;
    void fill_backdrop(const PpuLineConfig& c, PpuLinePixels& ln) const;
    void output_line(const PpuLineConfig& c, const PpuLinePixels& ln, int row, Image& img) const;

    // ppu_render_obj.cpp
    void evaluate_sprites(const PpuLineConfig& c, int scanline, PpuSpriteLine& out) const;
    void fetch_sprite_tiles(const PpuLineConfig& c, int index, int scanline, int& tiles, PpuSpriteLine& out) const;
    void draw_sprites(const PpuLineConfig& c, const PpuSpriteLine& spr, const std::uint8_t (&prio)[4],
                      PpuLinePixels& ln) const;

    // ppu_render_bg.cpp
    struct BgTile {
        std::uint16_t map = 0;
        std::uint16_t chr[4] = {};
    };
    // One tile of a layer line: its column on the screen, the row in the layer and the horizontal scroll value.
    struct BgSpot {
        int col = 0;
        int yy = 0;
        std::uint16_t hs = 0;
    };
    void fetch_bg_tiles(const PpuLineConfig& c, int layer, int bpp, int real_y, BgTile (&tiles)[33]) const;
    void read_tile_offset(const PpuLineConfig& c, int prev, BgScroll& off) const;
    void fetch_bg_tile(const PpuLayerConfig& l, int bpp, BgSpot spot, BgTile& t) const;
    void draw_bg(const PpuLineConfig& c, int layer, int bpp, int lo, int hi, int pal_base, int scanline,
                 int mosaic_counter, PpuLinePixels& ln) const;
    void draw_mode7(const PpuLineConfig& c, const PpuRegs& r, int layer, int lo, int hi, int scanline,
                    int mosaic_counter, PpuLinePixels& ln) const;

    // ppu_render_math.cpp
    void color_math(const PpuLineConfig& c, PpuLinePixels& ln) const;

    // decode_line_config ohne die ausgeblendeten Ebenen (render, hidden_layers).
    PpuLineConfig line_config(const PpuRegs& r) const;

    const PpuState& s_;
    std::uint8_t hidden_ = 0;
    int mode7_shift_ = 0;
};

}  // namespace evermore::ppu_internal

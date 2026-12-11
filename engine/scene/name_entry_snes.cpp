#include "scene/name_entry_snes.h"

#include <algorithm>

#include "text/language.h"
#include "text/window_snes.h"

namespace evermore {
namespace {

static_assert(kMosaicFlash.size() == kMenuFlashSteps, "Mosaik-Tabelle und Schrittzahl des Zustands");

// Fenster der Namenseingabe ($8D8000): Lage, Größe in Kacheln, erste Textzeile.
struct WinDef {
    WindowPlacement at;
    int width, height, top;
};
constexpr WinDef kTitleWin{{1, 2, 0x0C00, 0}, 20, 3, 7};  // $7E:034D
constexpr WinDef kNameWin{{5, 2, 0x0E80, 0},
                          NameEntryState::kNameWinWidth,
                          NameEntryState::kNameWinHeight,
                          NameEntryState::kNameWinTop};   // $7E:0379
constexpr WinDef kGridWin{{9, 2, 0x1100, 0}, 28, 8, 4};   // $7E:03A5, Raster 18 x 4
constexpr WinDef kHelpWin{{19, 2, 0x1880, 0}, 28, 6, 4};  // $7E:0435

// Sprite-Plätze im VRAM, wie der Platzverwalter des Spiels sie an dieser Stelle vergibt (am Abzug gemessen,
// der Verwalter $7D51/$97B2 ist nicht nachgebaut): vier 8x8-Plätze ab Kachel 9, ein 16x16-Platz bei $104.
constexpr int kGridSlot = 0x009;
constexpr int kNameSlot = 0x104;
constexpr std::uint16_t kSpriteAttr = 0x36;  // $9080D2 mit A = $36: Priorität 3, Palette 3
constexpr std::size_t kObjChr = 0xC000;      // OBJ-Kacheln ab VRAM-Byte $C000 ($2101 = $03)

TextWindow make_window(const WinDef& w) {
    return menu_window(w.width, w.height, w.top, 1);
}

void draw_window(const TextWindow& w, const WindowPattern& pattern, const WindowPlacement& p, TilemapMirror& mirror,
                 evermore::span<std::uint8_t> vram) {
    text_window_tilemap(w, p, mirror.map());
    text_window_upload(w, pattern, p, vram);
}

}  // namespace

void menu_scroll(NmiShadows& sh) {
    sh.vofs[0] = sh.vofs[1] = sh.vofs[2] = 0xFFFF;
    sh.hofs[0] = sh.hofs[1] = sh.hofs[2] = 0;
}

void menu_screen_setup(const NameEntryData& d, PpuState& ppu, PpuRegWriter& w) {
    // $8CBB0A, Menübild: Mode 4, BG1 8bpp-Hintergrund, BG2 Text, Farbmathematik halbe Addition von BG2 auf BG1.
    PpuRegs& r = ppu.regs;
    auto& v = ppu.vram;
    constexpr unsigned kSeq[][2] = {{0x2100, 0x8F}, {0x2101, 0x03}, {0x2107, 0x00}, {0x2108, 0x08},
                                    {0x210B, 0x02}, {0x2105, 0x04}, {0x212C, 0x13}, {0x212D, 0x02},
                                    {0x2131, 0x41}, {0x2130, 0x02}, {0x2106, 0x00}};
    for (const auto& q : kSeq) w.write(r, q[0], static_cast<std::uint8_t>(q[1]));
    put_palette(ppu.cgram, 0x20, d.pal_bg1);
    put_palette(ppu.cgram, 0, d.window_base.pal_text);
    put_palette(ppu.cgram, 8, d.pal_border);
    put_vram(v, 0x1F80 * 2, d.border_tiles);
    put_vram(v, 0x2000 * 2, d.bg1_chr);
    put_vram(v, 0x0000 * 2, d.bg1_map);
}

void menu_base_setup(const NameEntryData& d, PpuState& ppu, PpuRegWriter& w) {
    PpuRegs& r = ppu.regs;
    auto& v = ppu.vram;
    // $8CAED7, Fenstersystem: Kachel $3FF leer, $3FE voll (feste DMA aus $8C:AFD9 / $8C:AFDB), Textfarben,
    // Fenstermuster 0 ($0B17 = 0), Tilemap-Spiegel mit $0FFF gefüllt ($8CB3B2 über die Mode-7-Multiplikation).
    std::fill(v.begin() + 0x3FF0, v.begin() + 0x4000, std::uint8_t{0});
    std::fill(v.begin() + 0x3FE0, v.begin() + 0x3FF0, std::uint8_t{0xFF});
    put_palette(ppu.cgram, 0, d.window_base.pal_text);
    put_palette(ppu.cgram, 4, d.window_base.pal_pattern);
    put_vram(v, kVramPatternTiles, d.window_base.pattern_tiles);
    put_vram(v, kVramPatternTiles2, d.window_base.pattern_tiles2);
    fill_multiply(r, w, kMirrorFill);
    menu_screen_setup(d, ppu, w);
}

NameEntrySnes::NameEntrySnes(const NameEntryData& data, const PpuState& start)
    : d_(data), ppu_(start), sh_(NmiShadows::from(start.regs)) {}

void NameEntrySnes::setup(const NameEntryState& st) {
    // Aus dem Titel zuerst die Grundlage; aus dem Lademenü steht sie schon (auch dessen Textpalette bleibt).
    if (st.from() == NameEntryState::From::Title) menu_base_setup(d_, ppu_, writer_);
    if (st.from() == NameEntryState::From::Field) menu_screen_setup(d_, ppu_, writer_);  // $8CBB0A
    menu_scroll(sh_);
    // $8D8000: Rahmen in den Spiegel, vier Fenster, Texte und Raster. Das Spiel zeichnet über mehrere Bilder (so
    // lange rechnet die CPU, alles in der Zwangsaustastung); hier entsteht der Endstand in einem Bild.
    fill_multiply(ppu_.regs, writer_, kMirrorFill);
    TilemapMirror mirror;
    mirror.fill();
    text_border(mirror.map(), 1, 4, 15, 4);
    text_border(mirror.map(), 1, 8, 30, 10);
    text_border(mirror.map(), 1, 18, 30, 8);
    TextWindow title = make_window(kTitleWin);
    TextWindow grid = make_window(kGridWin);
    TextWindow help = make_window(kHelpWin);
    text_draw(title, d_.font, localized(d_.title_text, kNameTitleText));
    text_draw_grid(grid, d_.font, d_.chars, kNameGridCols);
    text_draw(help, d_.font, localized(d_.help_text, kNameHelpText));
    draw_window(title, d_.win_pattern, kTitleWin.at, mirror, ppu_.vram);
    draw_window(st.name_window(), d_.win_pattern, kNameWin.at, mirror, ppu_.vram);
    draw_window(grid, d_.win_pattern, kGridWin.at, mirror, ppu_.vram);
    draw_window(help, d_.win_pattern, kHelpWin.at, mirror, ppu_.vram);
    mirror.upload(ppu_.vram);
    uploaded_revision_ = st.name_revision();
}

void NameEntrySnes::load_cursor_graphics() {
    // $8CBC0C: Sprite-Palette ($90CFDB, A = $A8D0, X = 6), Grafik der Cursor in die Sprite-Plätze.
    put_palette(ppu_.cgram, 0xB1, d_.pal_obj);
    for (std::size_t i = 0; i < d_.grid_blocks.size(); ++i)
        put_vram(ppu_.vram, kObjChr + 32 * (kGridSlot + i), d_.grid_blocks[i]);
    for (std::size_t q = 0; q < 4; ++q) {
        const std::size_t tile = kNameSlot + (q & 1) + (q >> 1) * 16;
        put_vram(ppu_.vram, kObjChr + 32 * tile, evermore::span<const std::uint8_t>(d_.name_block).subspan(32 * q, 32));
    }
    cursor_graphics_ = true;
}

void NameEntrySnes::emit(const std::vector<SpriteChunk>& ms, int x, int y, int& slot_index) {
    // sprite_compose $809032: je Teil ein OAM-Eintrag, X/Y = Teil + Position, Attribut = (flags & $CE) + Basis,
    // Bit 8 der Kachelnummer in Attribut-Bit 0, Größe (16x16) und X-Bit 8 in die Zusatztabelle.
    for (std::size_t k = 0; k < ms.size(); ++k) {
        const SpriteChunk& c = ms[k];
        const bool big = c.flags & 1;
        const int slot = big ? kNameSlot : kGridSlot + static_cast<int>(k);
        const int i = slot_index++;
        const int sx = x + c.x, sy = y + c.y;
        auto& o = ppu_.oam;
        o[4 * i] = static_cast<std::uint8_t>(sx);
        o[4 * i + 1] = static_cast<std::uint8_t>(sy);
        o[4 * i + 2] = static_cast<std::uint8_t>(slot);
        o[4 * i + 3] = static_cast<std::uint8_t>(((c.flags & 0xCE) + kSpriteAttr) | (slot >> 8));
        const int byte = 0x200 + i / 4, shift = 2 * (i % 4);
        if (i % 4 == 0) o[byte] = 0;  // die Gruppe wird neu aufgebaut
        o[byte] = static_cast<std::uint8_t>(o[byte] | ((sx >> 8) & 1) << shift | (big ? 2 : 0) << shift);
    }
}

void NameEntrySnes::compose_cursors(const NameEntryState& st) {
    // OAM-Schatten: nach jeder Übertragung mit $E0 gefüllt, dann die Cursor ($8CBE20, $8CBDF5, $8096BA).
    std::fill(ppu_.oam.begin(), ppu_.oam.begin() + 512, std::uint8_t{0xE0});
    if (!st.cursors_visible()) return;
    int n = 0;
    const int row = st.cursor() / kNameGridCols, col = st.cursor() % kNameGridCols;
    const int cell_w = kGridWin.width * 8 / kNameGridCols, cell_h = (kGridWin.height * 8 - kGridWin.top) / 4;
    emit(d_.grid_cursor, kGridWin.at.map_col * 8 + col * cell_w, kGridWin.at.map_row * 8 + row * cell_h + kGridWin.top,
         n);
    const TextWindow& w = st.name_window();
    if (st.name_cursor_on())
        emit(d_.name_cursor, kNameWin.at.map_col * 8 + w.x, kNameWin.at.map_row * 8 + w.y + d_.font.height, n);
}

void NameEntrySnes::render(const NameEntryState& st) {
    const int f = st.frame() - 1;
    if (f == st.first_frame()) setup(st);
    if (st.cursors_created() && !cursor_graphics_) load_cursor_graphics();
    if (st.name_revision() != uploaded_revision_) {
        text_window_upload(st.name_window(), d_.win_pattern, kNameWin.at, ppu_.vram);
        uploaded_revision_ = st.name_revision();
    }
    if (cursor_graphics_) compose_cursors(st);
    if (st.flash_step() > 0)
        writer_.write(ppu_.regs, 0x2106, kMosaicFlash[static_cast<std::size_t>(st.flash_step() - 1)]);
    sh_.inidisp = st.blank() ? std::uint8_t{0x8F} : static_cast<std::uint8_t>(st.brightness());
    if (f >= st.first_frame() + 1) sh_.write(ppu_.regs, writer_);
}

}  // namespace evermore

#include "scene/name_entry.h"

#include <algorithm>
#include <stdexcept>

#include "text/dialogue.h"

namespace evermore {
namespace {

std::uint8_t at(Bytes rom, std::size_t i) {
    if (i >= rom.size()) throw std::out_of_range("read past the end of the ROM");
    return rom[i];
}

std::vector<std::uint8_t> bytes(Bytes rom, std::size_t snes, std::size_t n) {
    std::vector<std::uint8_t> out(n);
    for (std::size_t i = 0; i < n; ++i) out[i] = at(rom, (snes & 0x3FFFFF) + i);
    return out;
}

std::vector<std::uint8_t> cstr(Bytes rom, std::size_t snes) {
    std::vector<std::uint8_t> out;
    for (std::size_t o = snes & 0x3FFFFF; at(rom, o) != 0; ++o) out.push_back(rom[o]);
    return out;
}

// Metasprite: [count][dataoff], dann count Teile zu 5 Byte (flags, x, y, block).
std::vector<SpriteChunk> metasprite(Bytes rom, std::size_t snes) {
    const std::size_t base = snes & 0x3FFFFF;
    const int count = at(rom, base), dataoff = at(rom, base + 1);
    std::vector<SpriteChunk> out;
    for (int i = 0; i < count; ++i) {
        const std::size_t c = base + dataoff + 5 * static_cast<std::size_t>(i);
        SpriteChunk ch;
        ch.flags = at(rom, c);
        ch.x = static_cast<std::int8_t>(at(rom, c + 1));
        ch.y = static_cast<std::int8_t>(at(rom, c + 2));
        ch.block = static_cast<std::uint16_t>(at(rom, c + 3) | at(rom, c + 4) << 8);
        out.push_back(ch);
    }
    return out;
}

// Sprite-Grafikblock (docs/sprites.md "Sprite graphics blocks", docs/compression.md "Zero-word sprite codec"):
// 8x8 über $D90000 (Bank Byte2 & 0x7F + 0x52, 32 Byte), 16x16 über $EE0000 (+ 0x5A, 128 Byte); Bit 7 von Byte 2:
// Nullwort-Codec, je Statusbyte 8 Wörter, gesetztes Bit = 0x0000, sonst zwei Bytes.
std::vector<std::uint8_t> sprite_block(Bytes rom, std::uint16_t block, bool big) {
    const std::size_t e = (big ? 0x2E0000u : 0x190000u) + 3u * block;
    const unsigned b2 = at(rom, e + 2);
    const std::size_t addr = ((((b2 & 0x7Fu) + (big ? 0x5Au : 0x52u)) << 16) | at(rom, e) | at(rom, e + 1) << 8) & 0x3FFFFF;
    const std::size_t n = big ? 128 : 32;
    if (!(b2 & 0x80)) return bytes(rom, addr, n);
    std::vector<std::uint8_t> out;
    std::size_t p = addr;
    while (out.size() < n) {
        const unsigned status = at(rom, p++);
        for (int bit = 0; bit < 8 && out.size() < n; ++bit) {
            if (status >> bit & 1) {
                out.push_back(0);
                out.push_back(0);
            } else {
                out.push_back(at(rom, p++));
                out.push_back(at(rom, p++));
            }
        }
    }
    return out;
}

void put(std::vector<std::uint8_t>& mem, std::size_t at_byte, const std::vector<std::uint8_t>& data) {
    for (std::size_t i = 0; i < data.size() && at_byte + i < mem.size(); ++i) mem[at_byte + i] = data[i];
}

void put_cg(std::array<std::uint16_t, 256>& cg, int color, const std::vector<std::uint8_t>& data) {
    for (std::size_t i = 0; i + 1 < data.size() && color + static_cast<int>(i / 2) < 256; i += 2)
        cg[color + i / 2] = static_cast<std::uint16_t>(data[i] | data[i + 1] << 8);
}

// Fenster der Namenseingabe ($8D8000): Tilemap-Zeile, -Spalte, Breite, Höhe, VRAM-Wort, erste Textzeile.
struct WinDef {
    int row, col, width, height, vram_word, top;
};
constexpr WinDef kTitleWin{1, 2, 20, 3, 0x0C00, 7};   // $7E:034D
constexpr WinDef kNameWin{5, 2, 13, 2, 0x0E80, 2};    // $7E:0379
constexpr WinDef kGridWin{9, 2, 28, 8, 0x1100, 4};    // $7E:03A5, Raster 18 x 4
constexpr WinDef kHelpWin{19, 2, 28, 6, 0x1880, 4};   // $7E:0435
constexpr int kGridCols = 18, kGridCells = 72;

// Sprite-Plätze im VRAM, wie der Platzverwalter des Spiels sie an dieser Stelle vergibt (am Abzug gemessen,
// der Verwalter $7D51/$97B2 ist nicht nachgebaut): vier 8x8-Plätze ab Kachel 9, ein 16x16-Platz bei $104.
constexpr int kGridSlot = 0x009;
constexpr int kNameSlot = 0x104;
constexpr std::uint16_t kSpriteAttr = 0x36;  // $9080D2 mit A = $36: Priorität 3, Palette 3

TextWindow make_window(const WinDef& w, const NameEntryData& d) {
    return menu_window(d, w.row, w.col, w.width, w.height, w.vram_word, w.top, 1);
}

}  // namespace

TextWindow menu_window(const NameEntryData& d, int row, int col, int width, int height, int vram_word, int top,
                       int line_gap) {
    TextWindow t;
    t.space = 4;
    t.spacing = 1;
    t.line_gap = line_gap;
    t.margin = 0;
    t.top = top;
    t.map_row = row;
    t.map_col = col;
    t.vram_word = vram_word;
    t.width = width;
    t.height = height;
    t.tiles.assign(16 * static_cast<std::size_t>(width * height), 0);
    for (std::size_t i = 0; i < t.tiles.size(); ++i) t.tiles[i] = d.win_pattern[i & 15];
    t.x = t.margin;
    t.y = t.top;
    return t;
}

void menu_fill_multiply(PpuRegs& r, PpuRegWriter& w) {
    w.write(r, 0x211B, 0xFF);
    w.write(r, 0x211B, 0x0F);
    w.write(r, 0x211C, 0x01);
}

void menu_base_setup(const NameEntryData& d, PpuState& ppu, PpuRegWriter& w) {
    PpuRegs& r = ppu.regs;
    auto& v = ppu.vram;
    // $8CAED7, Fenstersystem: Kachel $3FF leer, $3FE voll (feste DMA aus $8C:AFD9 / $8C:AFDB), Textfarben,
    // Fenstermuster 0 ($0B17 = 0), Tilemap-Spiegel mit $0FFF gefüllt ($8CB3B2 über die Mode-7-Multiplikation).
    std::fill(v.begin() + 0x3FF0, v.begin() + 0x4000, std::uint8_t{0});
    std::fill(v.begin() + 0x3FE0, v.begin() + 0x3FF0, std::uint8_t{0xFF});
    put_cg(ppu.cgram, 0, d.pal_text);
    put_cg(ppu.cgram, 4, d.pal_pattern);
    put(v, 0x0B80 * 2, d.pattern_tiles);
    put(v, 0x1F40 * 2, d.pattern_tiles2);
    menu_fill_multiply(r, w);
    // $8CBB0A, Menübild: Mode 4, BG1 8bpp-Hintergrund, BG2 Text, Farbmathematik halbe Addition von BG2 auf BG1.
    const unsigned seq[][2] = {{0x2100, 0x8F}, {0x2101, 0x03}, {0x2107, 0x00}, {0x2108, 0x08}, {0x210B, 0x02},
                               {0x2105, 0x04}, {0x212C, 0x13}, {0x212D, 0x02}, {0x2131, 0x41}, {0x2130, 0x02},
                               {0x2106, 0x00}};
    for (const auto& q : seq) w.write(r, q[0], static_cast<std::uint8_t>(q[1]));
    put_cg(ppu.cgram, 0x20, d.pal_bg1);
    put_cg(ppu.cgram, 0, d.pal_text);
    put_cg(ppu.cgram, 8, d.pal_border);
    put(v, 0x1F80 * 2, d.border_tiles);
    put(v, 0x2000 * 2, d.bg1_chr);
    put(v, 0x0000 * 2, d.bg1_map);
}

NameEntryData extract_name_entry(Bytes rom) {
    NameEntryData d;
    d.font = read_font(rom, 0);
    d.chars = name_chars(rom);
    d.title_text = cstr(rom, 0xC52065);
    d.title_text.push_back(0);
    d.help_text = cstr(rom, 0xC5207A);
    d.help_text.push_back(0);
    d.default_boy = cstr(rom, 0xC50711);
    d.default_dog = cstr(rom, 0xC50712);
    const auto pat = bytes(rom, 0xC41F64, 16);
    std::copy(pat.begin(), pat.end(), d.win_pattern.begin());
    d.pattern_tiles = bytes(rom, 0xC41FF4, 0xA0);
    d.pattern_tiles2 = bytes(rom, 0xC42054, 0x10);
    d.border_tiles = bytes(rom, 0xC42534, 0x80);
    d.bg1_chr = bytes(rom, 0xC425B4, 0x1000);
    d.bg1_map = bytes(rom, 0xC43634, 0x700);
    d.pal_text = bytes(rom, 0xC424E4, 8);
    d.pal_pattern = bytes(rom, 0xC424C4, 8);
    d.pal_border = bytes(rom, 0xC4252C, 8);
    d.pal_bg1 = bytes(rom, 0xC435B4, 0x80);
    d.pal_obj = bytes(rom, 0x90A8D2, 0x1E);
    d.grid_cursor = metasprite(rom, 0xCD335A);
    d.name_cursor = metasprite(rom, 0xCD3353);
    if (d.grid_cursor.size() != 4 || d.name_cursor.size() != 1) throw std::runtime_error("name entry metasprites broken");
    for (const auto& c : d.grid_cursor) d.grid_blocks.push_back(sprite_block(rom, c.block, false));
    d.name_block = sprite_block(rom, d.name_cursor[0].block, true);
    return d;
}

NameEntryScene::NameEntryScene(const NameEntryData& data, Bytes rom, const PpuState& start, int first_frame, Who who,
                               From from)
    : d_(data), rom_(rom), who_(who), ppu_(start), frame_(first_frame), first_(first_frame), from_(from) {
    const PpuRegs& r = ppu_.regs;
    sh_.inidisp = r.inidisp;
    sh_.hofs = r.hofs;
    sh_.vofs = r.vofs;
    sh_.w12sel = r.w12sel;
    sh_.w34sel = r.w34sel;
    sh_.wobjsel = r.wobjsel;
    name_ = who == Who::Boy ? d_.default_boy : d_.default_dog;
}

void NameEntryScene::nmi_copy() {
    // Reihenfolge wie im NMI-Handler $808256-$80838B (wie engine/scene/boot.cpp).
    PpuRegs& r = ppu_.regs;
    writer_.write(r, 0x2100, sh_.inidisp);
    writer_.write_pair(r, 0x2113, sh_.hofs[3]);
    writer_.write_pair(r, 0x2114, sh_.vofs[3]);
    writer_.write_pair(r, 0x2111, sh_.hofs[2]);
    writer_.write_pair(r, 0x2112, sh_.vofs[2]);
    writer_.write_pair(r, 0x210F, sh_.hofs[1]);
    writer_.write_pair(r, 0x2110, sh_.vofs[1]);
    writer_.write_pair(r, 0x210D, sh_.hofs[0]);
    writer_.write_pair(r, 0x210E, sh_.vofs[0]);
    writer_.write(r, 0x2123, sh_.w12sel);
    writer_.write(r, 0x2124, sh_.w34sel);
    writer_.write(r, 0x2125, sh_.wobjsel);
}

void NameEntryScene::setup_frame() {
    auto& v = ppu_.vram;
    if (from_ == From::Title) menu_base_setup(d_, ppu_, writer_);
    sh_.vofs[0] = sh_.vofs[1] = sh_.vofs[2] = 0xFFFF;
    sh_.hofs[0] = sh_.hofs[1] = sh_.hofs[2] = 0;
    // $8D8000: Rahmen in den Spiegel, vier Fenster, Texte und Raster. Das Spiel zeichnet über mehrere Bilder (so
    // lange rechnet die CPU, alles in der Zwangsaustastung); hier entsteht der Endstand in einem Bild.
    menu_fill_multiply(ppu_.regs, writer_);
    std::vector<std::uint8_t> map(0x10000, 0);
    for (int i = 0; i < 1024; ++i) {
        map[0x1000 + 2 * i] = 0xFF;
        map[0x1000 + 2 * i + 1] = 0x0F;
    }
    text_border(map, 1, 4, 15, 4);
    text_border(map, 1, 8, 30, 10);
    text_border(map, 1, 18, 30, 8);
    TextWindow title = make_window(kTitleWin, d_);
    TextWindow grid = make_window(kGridWin, d_);
    TextWindow help = make_window(kHelpWin, d_);
    name_win_ = make_window(kNameWin, d_);
    text_draw(title, d_.font, rom_, d_.title_text);
    text_draw_grid(grid, d_.font, d_.chars, kGridCols);
    std::vector<std::uint8_t> nm = name_;
    nm.push_back(0);
    if (!name_.empty()) text_draw(name_win_, d_.font, rom_, nm);
    text_draw(help, d_.font, rom_, d_.help_text);
    for (const TextWindow* w : {&title, &name_win_, &grid, &help}) {
        text_window_tilemap(*w, map);
        text_window_upload(*w, v);
    }
    // $8CB397 lädt 0x700 Byte des Spiegels (Tilemap-Zeilen 0-27).
    for (std::size_t i = 0; i < 0x700; ++i) v[0x1000 + i] = map[0x1000 + i];
}

void NameEntryScene::emit(const std::vector<SpriteChunk>& ms, int x, int y, int& slot_index, bool& any_in_group1) {
    // sprite_compose $809032: je Teil ein OAM-Eintrag, X/Y = Teil + Position, Attribut = (flags & $CE) + Basis,
    // Bit 8 der Kachelnummer in Attribut-Bit 0, Größe (16x16) und X-Bit 8 in die Zusatztabelle.
    for (const SpriteChunk& c : ms) {
        const bool big = c.flags & 1;
        const int slot = big ? kNameSlot : kGridSlot + static_cast<int>(&c - ms.data());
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
        if (i / 4 == 1) any_in_group1 = true;
    }
}

void NameEntryScene::compose_sprites() {
    // OAM-Schatten: nach jeder Übertragung mit $E0 gefüllt, dann die Cursor ($8CBE20, $8CBDF5, $8096BA).
    auto& o = ppu_.oam;
    std::fill(o.begin(), o.begin() + 512, std::uint8_t{0xE0});
    int n = 0;
    bool g1 = false;
    const int row = cursor_ / kGridCols, col = cursor_ % kGridCols;
    const int line_w = kGridWin.width * 8;
    const int cell_w = line_w / kGridCols, cell_h = (kGridWin.height * 8 - kGridWin.top) / 4;
    emit(d_.grid_cursor, kGridWin.col * 8 + col * cell_w, kGridWin.row * 8 + row * cell_h + kGridWin.top, n, g1);
    // Namenscursor: Animationsskript blinkt 16 Bilder an, 16 aus (Metasprite $CB:0001 ohne Teile).
    if ((anim_ % 32) < 16)
        emit(d_.name_cursor, kNameWin.col * 8 + name_win_.x, kNameWin.row * 8 + name_win_.y + d_.font.height, n, g1);
    ++anim_;
}

void NameEntryScene::add_char(std::uint8_t c) {
    // $8CBD6E: nur wenn die Glyphe noch passt (x + Breite < Zeilenbreite + Rand), dann $8CA761.
    const int g = glyph_index(c);
    if (g < 0) return;
    const int width = d_.font.glyphs[g].width;
    if (width + name_win_.x >= name_win_.width * 8 - 2 * name_win_.margin + name_win_.margin) return;
    name_.push_back(c);
    if (c == 0x20) {
        name_win_.x += name_win_.space;
    } else {
        text_blit(name_win_, d_.font, g, name_win_.x, name_win_.y);
        name_win_.x += width + name_win_.spacing;
    }
    upload_name_window();
}

void NameEntryScene::delete_char() {
    // $8CBDA9: letztes Zeichen weg; Leerzeichen nur Cursor zurück, sonst Rechteck (Breite + 1) x (Höhe + 1) ab der
    // neuen Position mit der Hintergrundkachel überschreiben ($8CACE6).
    if (name_.empty()) return;
    const std::uint8_t c = name_.back();
    name_.pop_back();
    if (c == 0x20) {
        name_win_.x -= name_win_.space;
        return;
    }
    const int g = glyph_index(c);
    const int width = d_.font.glyphs[g].width;
    name_win_.x = (name_win_.x - name_win_.spacing - width) & 0xFF;
    const int hp = name_win_.height * 8;
    for (int yy = name_win_.y; yy < name_win_.y + d_.font.height + 1 && yy < hp; ++yy)
        for (int xx = name_win_.x; xx < name_win_.x + width + 1 && xx < name_win_.width * 8; ++xx) {
            const std::size_t o = static_cast<std::size_t>(xx >> 3) * hp * 2 + static_cast<std::size_t>(yy) * 2;
            const unsigned bit = 0x80u >> (xx & 7);
            for (int p = 0; p < 2; ++p) {
                const std::uint8_t want = d_.win_pattern[(yy & 7) * 2 + p] & bit;
                name_win_.tiles[o + p] = static_cast<std::uint8_t>((name_win_.tiles[o + p] & ~bit) | want);
            }
        }
    upload_name_window();
}

void NameEntryScene::upload_name_window() { text_window_upload(name_win_, ppu_.vram); }

void NameEntryScene::create_sprites() {
    // $8CBC0C: Sprite-Palette ($90CFDB, A = $A8D0, X = 6), zwei Cursor-Objekte ($9080CE mit $5D06 und $5D02),
    // Grafik in die Sprite-Plätze, dann zeichnet die Schleife im ersten Bild zweimal ($8CBC2A).
    put_cg(ppu_.cgram, 0xB1, d_.pal_obj);
    for (int i = 0; i < 4; ++i) put(ppu_.vram, 0xC000 + 32 * static_cast<std::size_t>(kGridSlot + i), d_.grid_blocks[i]);
    for (int q = 0; q < 4; ++q) {
        const int tile = kNameSlot + (q & 1) + (q >> 1) * 16;
        put(ppu_.vram, 0xC000 + 32 * static_cast<std::size_t>(tile),
            std::vector<std::uint8_t>(d_.name_block.begin() + 32 * q, d_.name_block.begin() + 32 * q + 32));
    }
    sprites_on_ = true;
    anim_ = 0;
    compose_sprites();
    compose_sprites();
}

void NameEntryScene::step(std::uint16_t buttons) {
    const int f = frame_;
    sound_ = 0;
    const std::uint16_t input = pending_;
    pending_ = buttons;

    if (f == first_) setup_frame();
    const int sprites_at = first_ + (from_ == From::Title ? kSpritesAfter : kSpritesAfterMenu);
    if (f == sprites_at) {
        create_sprites();
        fade_in_ = 1;
    } else if (flash_frame_ >= 0) {
        // $8CBF53: Mosaik auf allen Ebenen, Größe 1 bis 5 und zurück, ein Schritt pro Bild ($8CBA02), dann
        // $8D824F zurück in die Eingabe ($8CBBE4 legt die Cursor neu an, Cursorposition bleibt).
        static constexpr std::uint8_t kMosaic[] = {0x1F, 0x2F, 0x3F, 0x4F, 0x5F, 0x4F, 0x3F, 0x2F, 0x1F, 0x00};
        const int k = f - flash_frame_;
        if (k >= 1 && k <= 10) writer_.write(ppu_.regs, 0x2106, kMosaic[k - 1]);
        if (k == 11) {
            create_sprites();
            flash_frame_ = -1;
        }
    } else if (sprites_on_ && finish_frame_ < 0) {
        // Eingabe: $0104 & $DF00 mit Wiederholung $808838.
        const std::uint16_t held = input & 0xDF00;
        std::uint16_t act = 0;
        if (!held) {
            held_prev_ = 0;
            repeat_ = 15;
        } else if (held & held_prev_) {
            if (--repeat_ == 0) {
                repeat_ = 5;
                act = held;
            }
        } else {
            held_prev_ = held;
            repeat_ = 15;
            act = held;
        }
        bool finish = false;
        if (act & 0x0200) {
            sound_ = 0x03;
            cursor_ = cursor_ == 0 ? kGridCells - 1 : cursor_ - 1;
        } else if (act & 0x0100) {
            sound_ = 0x03;
            cursor_ = cursor_ + 1 >= kGridCells ? 0 : cursor_ + 1;
        } else if (act & 0x0800) {
            sound_ = 0x03;
            cursor_ -= kGridCols;
            if (cursor_ < 0) cursor_ += kGridCells;
        } else if (act & 0x0400) {
            sound_ = 0x03;
            cursor_ += kGridCols;
            if (cursor_ >= kGridCells) cursor_ -= kGridCells;
        } else if (act & 0x8000) {
            anim_ = 0;  // $908115 setzt die Blinkschleife zurück
            const std::uint8_t c = d_.chars[static_cast<std::size_t>(cursor_)];
            if (c == 0x7F) {
                sound_ = 0x3F;
                delete_char();
            } else if (c == 0x7E) {
                finish = true;
            } else {
                sound_ = 0x40;
                add_char(c);
            }
        } else if (act & 0x4000) {
            sound_ = 0x3F;
            anim_ = 0;
            delete_char();
        } else if (act & 0x1000) {
            finish = true;
        }
        if (finish) {
            sound_ = 0x12;
            if (name_.empty()) flash_frame_ = f;  // $8D824F: leerer Name, blinken und weiter
            else finish_frame_ = f;
        }
        if (finish_frame_ < 0 && flash_frame_ < 0) compose_sprites();
        else std::fill(ppu_.oam.begin(), ppu_.oam.begin() + 512, std::uint8_t{0xE0});
    }
    // Helligkeit: Einblenden 1 pro Bild bis 15, Ausblenden vier Bilder nach dem Ende 1 pro Bild bis 1.
    if (fade_in_ > 0 && fade_in_ <= 15) sh_.inidisp = static_cast<std::uint8_t>(fade_in_++);
    if (finish_frame_ >= 0 && f >= finish_frame_ + 4) {
        const int b = 15 - (f - finish_frame_ - 3);
        sh_.inidisp = static_cast<std::uint8_t>(std::max(b, 1));
        if (f == finish_frame_ + 17) done_ = true;  // Bild finish + 18 gehört der nächsten Szene
    }
    if (f >= first_ + 1) nmi_copy();
    ++frame_;
}

}  // namespace evermore

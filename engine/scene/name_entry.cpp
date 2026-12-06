#include "scene/name_entry.h"

#include <algorithm>
#include <stdexcept>

#include "text/rom_read.h"

namespace evermore {
namespace {

// ROM-Adressen der Namenseingabe (SNES-Adressen, HiROM).
constexpr std::uint32_t kTitleText = 0xC52065;  // "Enter Character Name"
constexpr std::uint32_t kHelpText = 0xC5207A;
constexpr std::uint32_t kDefaultBoy = 0xC50711;
constexpr std::uint32_t kDefaultDog = 0xC50712;
constexpr std::uint32_t kPatternTiles = 0xC41FF4;   // Fenstermuster 0, 0xA0 Byte
constexpr std::uint32_t kPatternTiles2 = 0xC42054;  // 0x10 Byte
constexpr std::uint32_t kBorderTiles = 0xC42534;    // 0x80 Byte
constexpr std::uint32_t kBg1Chr = 0xC425B4;         // 0x1000 Byte
constexpr std::uint32_t kBg1Map = 0xC43634;         // 0x700 Byte
constexpr std::uint32_t kPalText = 0xC424E4;
constexpr std::uint32_t kPalMenuText = 0xC42524;  // $8DC6E1, $8DD688
constexpr std::uint32_t kPalPattern = 0xC424C4;
constexpr std::uint32_t kPalBorder = 0xC4252C;
constexpr std::uint32_t kPalBg1 = 0xC435B4;
constexpr std::uint32_t kPalObj = 0x90A8D2;
constexpr std::uint32_t kGridCursor = 0xCD335A;  // Metasprite
constexpr std::uint32_t kNameCursor = 0xCD3353;  // Metasprite
// Sprite-Grafikblöcke: Tabellen $D9:0000 (8x8) und $EE:0000 (16x16), 3 Byte je Block; Bank des Blocks = Byte 2
// & 0x7F + 0x52 bzw. + 0x5A.
constexpr std::uint32_t kBlockTable8 = 0xD90000;
constexpr std::uint32_t kBlockTable16 = 0xEE0000;
constexpr unsigned kBlockBank8 = 0x52, kBlockBank16 = 0x5A;

// Metasprite: [count][dataoff], dann count Teile zu 5 Byte (flags, x, y, block).
std::vector<SpriteChunk> metasprite(Bytes rom, std::uint32_t snes) {
    const std::size_t base = rom_offset(snes);
    const int count = rom_u8(rom, base), dataoff = rom_u8(rom, base + 1);
    std::vector<SpriteChunk> out;
    for (int i = 0; i < count; ++i) {
        const std::size_t c = base + static_cast<std::size_t>(dataoff) + 5 * static_cast<std::size_t>(i);
        SpriteChunk ch;
        ch.flags = rom_u8(rom, c);
        ch.x = static_cast<std::int8_t>(rom_u8(rom, c + 1));
        ch.y = static_cast<std::int8_t>(rom_u8(rom, c + 2));
        ch.block = rom_u16(rom, c + 3);
        out.push_back(ch);
    }
    return out;
}

// Sprite-Grafikblock (docs/sprites.md "Sprite graphics blocks", docs/compression.md "Zero-word sprite codec"):
// 8x8 über $D90000 (Bank Byte2 & 0x7F + 0x52, 32 Byte), 16x16 über $EE0000 (+ 0x5A, 128 Byte); Bit 7 von Byte 2:
// Nullwort-Codec, je Statusbyte 8 Wörter, gesetztes Bit = 0x0000, sonst zwei Bytes.
std::vector<std::uint8_t> sprite_block(Bytes rom, std::uint16_t block, bool big) {
    const std::size_t e = rom_offset(big ? kBlockTable16 : kBlockTable8) + 3u * block;
    const unsigned b2 = rom_u8(rom, e + 2);
    const auto snes =
        static_cast<std::uint32_t>(((b2 & 0x7Fu) + (big ? kBlockBank16 : kBlockBank8)) << 16 | rom_u16(rom, e));
    const std::size_t addr = rom_offset(snes);
    const std::size_t n = big ? 128 : 32;
    if (!(b2 & 0x80)) return rom_bytes(rom, addr, n);
    std::vector<std::uint8_t> out;
    std::size_t p = addr;
    while (out.size() < n) {
        const unsigned status = rom_u8(rom, p++);
        for (int bit = 0; bit < 8 && out.size() < n; ++bit) {
            if (status >> bit & 1) {
                out.insert(out.end(), {0, 0});
            } else {
                out.push_back(rom_u8(rom, p++));
                out.push_back(rom_u8(rom, p++));
            }
        }
    }
    return out;
}

std::vector<std::uint8_t> rom_at(Bytes rom, std::uint32_t snes, std::size_t n) {
    return rom_bytes(rom, rom_offset(snes), n);
}

}  // namespace

NameEntryData extract_name_entry(Bytes rom) {
    NameEntryData d;
    d.font = read_font(rom, 0);
    d.chars = name_chars(rom);
    if (d.chars.size() != kNameGridCells)
        throw std::runtime_error("Namenseingabe: Zeichenraster $8C:B9B9 hat nicht 72 Codes");
    d.title_text = rom_cstr(rom, rom_offset(kTitleText), true);
    d.help_text = rom_cstr(rom, rom_offset(kHelpText), true);
    d.default_boy = rom_cstr(rom, rom_offset(kDefaultBoy));
    d.default_dog = rom_cstr(rom, rom_offset(kDefaultDog));
    d.win_pattern = window_pattern(rom);
    d.pattern_tiles = rom_at(rom, kPatternTiles, 0xA0);
    d.pattern_tiles2 = rom_at(rom, kPatternTiles2, 0x10);
    d.border_tiles = rom_at(rom, kBorderTiles, 0x80);
    d.bg1_chr = rom_at(rom, kBg1Chr, 0x1000);
    d.bg1_map = rom_at(rom, kBg1Map, 0x700);
    d.pal_text = rom_at(rom, kPalText, 8);
    d.pal_menu_text = rom_at(rom, kPalMenuText, 8);
    d.pal_pattern = rom_at(rom, kPalPattern, 8);
    d.pal_border = rom_at(rom, kPalBorder, 8);
    d.pal_bg1 = rom_at(rom, kPalBg1, 0x80);
    d.pal_obj = rom_at(rom, kPalObj, 0x1E);
    d.grid_cursor = metasprite(rom, kGridCursor);
    d.name_cursor = metasprite(rom, kNameCursor);
    if (d.grid_cursor.size() != 4 || d.name_cursor.size() != 1)
        throw std::runtime_error("Namenseingabe: Metasprites $CD:335A/$CD:3353 kaputt");
    for (const auto& c : d.grid_cursor) d.grid_blocks.push_back(sprite_block(rom, c.block, false));
    d.name_block = sprite_block(rom, d.name_cursor[0].block, true);
    return d;
}

TextWindow menu_window(int width, int height, int top, int line_gap) {
    TextWindow t;
    t.space = 4;
    t.spacing = 1;
    t.line_gap = line_gap;
    t.margin = 0;
    t.top = top;
    t.width = width;
    t.height = height;
    text_window_clear(t);
    return t;
}

NameEntryState::NameEntryState(const NameEntryData& data, int first_frame, Who who, From from)
    : d_(data),
      from_(from),
      frame_(first_frame),
      first_(first_frame),
      name_(who == Who::Boy ? data.default_boy : data.default_dog),
      name_win_(menu_window(kNameWinWidth, kNameWinHeight, kNameWinTop, 1)) {
    if (!name_.empty()) {
        std::vector<std::uint8_t> nm = name_;
        nm.push_back(0);
        text_draw(name_win_, d_.font, nm);
    }
}

void NameEntryState::create_cursors() {
    // $8CBC0C: zwei Cursor-Objekte, dann zeichnet die Schleife im ersten Bild zweimal ($8CBC2A).
    cursors_created_ = true;
    blink_ = 0;
    tick_blink();
    tick_blink();
}

void NameEntryState::tick_blink() {
    // Animationsskript des Namenscursors: 16 Bilder an, 16 aus (Metasprite $CB:0001 ohne Teile).
    name_cursor_on_ = (blink_ % 32) < 16;
    ++blink_;
}

void NameEntryState::move(std::uint16_t act) {
    sound_ = 0x03;
    if (pressed(act, Pad::Left))
        cursor_ = cursor_ == 0 ? kNameGridCells - 1 : cursor_ - 1;
    else if (pressed(act, Pad::Right))
        cursor_ = cursor_ + 1 >= kNameGridCells ? 0 : cursor_ + 1;
    else if (pressed(act, Pad::Up))
        cursor_ = cursor_ < kNameGridCols ? cursor_ + kNameGridCells - kNameGridCols : cursor_ - kNameGridCols;
    else
        cursor_ = cursor_ + kNameGridCols >= kNameGridCells ? cursor_ + kNameGridCols - kNameGridCells
                                                            : cursor_ + kNameGridCols;
}

void NameEntryState::handle(std::uint16_t act) {
    bool finish = false;
    if (pressed(act, Pad::Left) || pressed(act, Pad::Right) || pressed(act, Pad::Up) || pressed(act, Pad::Down)) {
        move(act);
    } else if (pressed(act, Pad::B)) {
        blink_ = 0;  // $908115 setzt die Blinkschleife zurück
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
    } else if (pressed(act, Pad::Y)) {
        sound_ = 0x3F;
        blink_ = 0;
        delete_char();
    } else if (pressed(act, Pad::Start)) {
        finish = true;
    }
    if (finish) {
        sound_ = 0x12;
        if (name_.empty())
            flash_frame_ = frame_;  // $8D824F: leerer Name, blinken und weiter
        else
            finish_frame_ = frame_;
    }
}

void NameEntryState::add_char(std::uint8_t c) {
    // $8CBD6E: nur wenn die Glyphe noch passt (x + Breite < Zeilenbreite + Rand), dann $8CA761.
    const int g = glyph_index(c);
    if (g < 0) return;
    TextWindow& w = name_win_;
    const int width = d_.font.glyphs[static_cast<std::size_t>(g)].width;
    if (width + w.x >= w.width * 8 - 2 * w.margin + w.margin) return;
    name_.push_back(c);
    if (c == 0x20) {
        w.x += w.space;
    } else {
        text_blit(w, d_.font, g, w.x, w.y);
        w.x += width + w.spacing;
    }
    ++name_revision_;
}

void NameEntryState::delete_char() {
    // $8CBDA9: letztes Zeichen weg; ein Leerzeichen setzt nur die Schreibposition zurück. Sonst überschreibt das Spiel
    // das Rechteck (Breite + 1) x (Höhe + 1) ab der neuen Position mit der Hintergrundkachel ($8CACE6), genau Glyphe
    // und Schatten des letzten Zeichens: dessen Eintrag fällt weg, die Schreibposition geht an seinen Anfang.
    if (name_.empty()) return;
    const std::uint8_t c = name_.back();
    name_.pop_back();
    TextWindow& w = name_win_;
    if (c == 0x20) {
        w.x -= w.space;
        return;
    }
    if (w.glyphs.empty()) return;
    w.x = w.glyphs.back().x;
    w.glyphs.pop_back();
    ++name_revision_;
}

void NameEntryState::step_brightness(int f) {
    // Einblenden 1 pro Bild bis 15, Ausblenden vier Bilder nach dem Ende 1 pro Bild bis 1, im Bild danach
    // Zwangsaustastung ($808C70: $8EE563 nach der Rückkehr aus $8D824F; Orakel: Helligkeit 1 in 2619, $8F ab 2620).
    // Fertig ist die Szene ein Bild nach dem ersten schwarzen (auch 2621 ist im Orakel schwarz): so zeigt der Ablauf
    // das schwarze Bild noch, bevor er wechselt, und es bleibt kein harter Schnitt.
    if (fade_in_ > 0 && fade_in_ <= 15) {
        brightness_ = fade_in_++;
        blank_ = false;
    }
    if (finish_frame_ >= 0 && f >= finish_frame_ + 4) {
        brightness_ = std::max(15 - (f - finish_frame_ - 3), 1);
        blank_ = f >= finish_frame_ + 18;
        if (f == finish_frame_ + 19) done_ = true;
    }
}

void NameEntryState::step(std::uint16_t buttons) {
    const int f = frame_;
    sound_ = 0;
    flash_step_ = 0;
    const std::uint16_t input = pending_;
    pending_ = buttons;
    const int sprites_at = first_ + (from_ == From::Title ? kSpritesAfter : kSpritesAfterMenu);
    if (f == sprites_at) {
        create_cursors();
        fade_in_ = 1;
    } else if (flash_frame_ >= 0) {
        // $8CBF53, ein Schritt pro Bild ($8CBA02), dann $8D824F zurück in die Eingabe ($8CBBE4 legt die Cursor
        // neu an, die Cursorposition bleibt).
        const int k = f - flash_frame_;
        if (k >= 1 && k <= kMenuFlashSteps) flash_step_ = k;
        if (k == kMenuFlashSteps + 1) {
            flash_frame_ = -1;
            create_cursors();
        }
    } else if (cursors_created_ && finish_frame_ < 0) {
        handle(repeat_.update(input));
        if (cursors_visible()) tick_blink();
    }
    step_brightness(f);
    ++frame_;
}

}  // namespace evermore

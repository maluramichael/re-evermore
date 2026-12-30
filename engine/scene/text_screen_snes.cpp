#include "scene/text_screen_snes.h"

#include <algorithm>

#include "core/bytes.h"
#include "script/text_box.h"

namespace evermore {

namespace {
constexpr std::size_t kTextColors = 0x0424E4;   // $C4:24E4: CGRAM 0-3 der Textfenster (docs/text.md)
constexpr int kMapRing = 32;                    // Zeilen und Spalten der Tilemap
constexpr std::uint16_t kLastPattern = 0x1FE4;  // neun Muster zu 16 Byte ab kWindowPattern0
}  // namespace

WindowPlacement window_placement(evermore::span<const std::uint8_t> memory, std::uint16_t record) {
    using namespace script;
    WindowPlacement p;
    p.map_row = peek_u16(memory, record + kTextRow);
    p.map_col = peek_u16(memory, record + kTextCol);
    p.vram_word = peek_u16(memory, record + kTextVram);
    p.attr = peek_u16(memory, record + kTextAttr);
    // Ein Wert außerhalb der neun Muster (noch kein Fenster gesetzt) gilt als Muster 0.
    const std::uint16_t pattern = peek_u16(memory, record + kTextPattern);
    if (pattern >= kWindowPattern0 && pattern <= kLastPattern) p.pattern = pattern;
    return p;
}

TextScreenSnes::TextScreenSnes(Bytes rom) : rom_(rom) {
    window_pattern(rom, kLastPattern);  // Extraktionsgrenze: alle Muster liegen in der ROM
    for (std::size_t i = 0; i < text_colors_.size(); ++i) text_colors_[i] = read_u16(rom, kTextColors + 2 * i);
}

void TextScreenSnes::put_entry(int row, int col, std::uint16_t entry) {
    write_u16(vram,
              kBg3MapByte + 2 * static_cast<std::size_t>((row & (kMapRing - 1)) * kMapRing + (col & (kMapRing - 1))),
              entry);
}

void TextScreenSnes::fill(int row0, int rows, int col0, int cols, std::uint16_t entry) {
    for (int row = row0; row < row0 + rows; ++row)
        for (int col = col0; col < col0 + cols; ++col) put_entry(row, col, entry);
}

void TextScreenSnes::place(const TextWindow& window, const WindowPlacement& p) {
    text_window_tilemap(window, p, vram);
    built_ = true;
}

void TextScreenSnes::close(const TextWindow& window, const WindowPlacement& p) {
    text_window_close_map(window, p, vram);
}

void TextScreenSnes::roll_up(const TextWindow& window, const WindowPlacement& p, int height) {
    fill(p.map_row + height + 1, 1, p.map_col - 1, window.width + 2, kBg3ClosedEntry);
    TextWindow shorter = window;
    shorter.height = height;
    text_window_frame(shorter, p, vram);
}

void TextScreenSnes::roll_down(const TextWindow& window, const WindowPlacement& p, int rows) {
    text_window_tilemap(window, p, vram, kTextMapWord, rows);
    TextWindow shorter = window;
    shorter.height = rows;
    text_window_frame(shorter, p, vram);
    built_ = true;
}

void TextScreenSnes::frame(const TextWindow& window, const WindowPlacement& p) {
    text_window_frame(window, p, vram);
}

void TextScreenSnes::more_mark(const TextWindow& window, const WindowPlacement& p, bool shown) {
    constexpr std::uint16_t kMoreMark = 0x27E8, kMoreGone = 0xE572;  // Tilemap-Wörter im Rahmen
    put_entry(p.map_row + window.height, p.map_col + window.width - 2, shown ? kMoreMark : kMoreGone);
}

void TextScreenSnes::reset_map(evermore::span<const std::uint8_t> before) {
    fill(0, 28, 0, kMapRing, kBg3BlankEntry);
    std::copy(before.begin() + kBg3MapByte + kBg3MirrorBytes, before.begin() + kBg3MapByte + kBg3MapBytes,
              vram.begin() + kBg3MapByte + kBg3MirrorBytes);
}

void TextScreenSnes::reset_after_menu(evermore::span<const std::uint8_t> menu_vram) {
    if (menu_vram.size() == vram.size())
        std::copy(menu_vram.begin() + kBg3MapByte, menu_vram.begin() + kBg3HudCharsByte, vram.begin() + kBg3MapByte);
    fill(0, 28, 0, kMapRing, kBg3BlankEntry);
    built_ = false;
}

void TextScreenSnes::upload(const ScriptWindow& window, evermore::span<const std::uint8_t> memory) {
    const WindowPlacement p = window_placement(memory, window.record);
    text_window_upload(window.content, window_pattern(rom_, p.pattern), p, vram);
}

void TextScreenSnes::write(PpuState& s, const TextScreen& text, evermore::span<const std::uint8_t> memory) {
    // CGRAM 1-3 sind die Textfarben; Farbe 0 (Hintergrund) setzt die Szene mit der Farbblende.
    std::copy(text_colors_.begin() + 1, text_colors_.end(), s.cgram.begin() + 1);
    // The original uploads in the order of the calls ($808650 fills a queue): scripts open the dialogue, then the purse
    // (for example $9788C6). The main window also counts while closed: the ring title is drawn without opening it.
    if (built_) upload(text.main, memory);
    if (text.second.open) upload(text.second, memory);
    std::copy(vram.begin() + kBg3MapByte, vram.begin() + kBg3HudCharsByte, s.vram.begin() + kBg3MapByte);
}

}  // namespace evermore

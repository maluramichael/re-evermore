#include "scene/text_screen_snes.h"

#include <algorithm>

#include "core/bytes.h"
#include "script/text_box.h"

namespace evermore {

namespace {
constexpr std::size_t kTextColors = 0x0424E4;  // $C4:24E4: CGRAM 0-3 der Textfenster (docs/text.md)
constexpr int kMapRing = 32;                   // Zeilen und Spalten der Tilemap
}  // namespace

WindowPlacement window_placement(std::span<const std::uint8_t> memory) {
    using namespace script;
    WindowPlacement p;
    p.map_row = peek_u16(memory, kTextWindows + kTextRow);
    p.map_col = peek_u16(memory, kTextWindows + kTextCol);
    p.vram_word = peek_u16(memory, kTextWindows + kTextVram);
    p.attr = peek_u16(memory, kTextWindows + kTextAttr);
    return p;
}

TextScreenSnes::TextScreenSnes(Bytes rom) : pattern_(window_pattern(rom)) {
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
    fill(p.map_row - 1, window.height + 2, p.map_col - 1, window.width + 2, kBg3ClosedEntry);
}

void TextScreenSnes::reset_map(std::span<const std::uint8_t> before) {
    fill(0, 28, 0, kMapRing, kBg3BlankEntry);
    std::copy(before.begin() + kBg3MapByte + kBg3MirrorBytes, before.begin() + kBg3HudCharsByte,
              vram.begin() + kBg3MapByte + kBg3MirrorBytes);
}

void TextScreenSnes::write(PpuState& s, const TextWindow& window, const WindowPlacement& p) {
    // CGRAM 1-3 sind die Textfarben; Farbe 0 (Hintergrund) setzt die Szene mit der Farbblende.
    std::copy(text_colors_.begin() + 1, text_colors_.end(), s.cgram.begin() + 1);
    if (built_) text_window_upload(window, pattern_, p, vram);
    std::copy(vram.begin() + kBg3MapByte, vram.begin() + kBg3HudCharsByte, s.vram.begin() + kBg3MapByte);
}

}  // namespace evermore

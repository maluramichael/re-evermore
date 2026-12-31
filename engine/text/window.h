#pragma once
// Secret of Evermore text windows lay out and draw text as in the game (secret-of-evermore-re soe/fonts.py
// TextWindow, docs/text.md) with no ROM code or ROM access at runtime.
//
// The game keeps a structure per window at $7E:034D (fields below with their offsets) and a tile buffer in
// WRAM. TextWindow keeps the write position, spacing, flags, size, and placed glyphs
// with their positions, colors, and shadows. See text/window_snes.h for SNES tiles (2bpp, column-major as in the
// game buffer) and their VRAM and tilemap positions. The renderer $8CA198 measures word by word, wraps when a word
// no longer fits on the line, and draws the line through $8CA761/$8CA960: glyph in color 1,
// shadow in color 2 one pixel down and right (0x8F disables it). Flag 8 uses color 3. Flag 4
// (0x98) uses color 2 for the glyph and color 1 for its shadow.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "text/font.h"

namespace evermore {

// Window structure flags ($12).
constexpr unsigned kTextNoShadow = 0x01;
constexpr unsigned kTextBold = 0x02;
constexpr unsigned kTextInverted = 0x04;
constexpr unsigned kTextColor3 = 0x08;
constexpr unsigned kTextCenter = 0x10;
constexpr unsigned kTextRight = 0x20;
constexpr unsigned kTextSlow = 0x40;
constexpr unsigned kTextDone = 0x80;
constexpr unsigned kTextNoWrap = 0x400;
// Engine-only flag that restores the background in place of a glyph ($8CACE6). Covers width + 1
// times height + 1 pixel, including the shadow from the line above.
constexpr unsigned kTextErase = 0x10000;

// Placed glyph: image, position in window pixels, and drawing flags (kTextNoShadow, kTextInverted, kTextColor3)
// at placement. Bold draws the same glyph twice, offset by one pixel.
struct PlacedGlyph {
    Glyph glyph;
    int height = 0, columns = 0;  // font dimensions
    int x = 0, y = 0;
    unsigned style = 0;
};

// Choice answer (0x8A, 0x8B in text): pointer is stored here when selected ($061F).
struct TextChoice {
    int x = 0, y = 0;
    int glyph = 0;  // cursor glyph 0x60 or 0x61
};

struct TextWindow {
    int x = 0;                        // $00 write position in pixels
    int y = 0;                        // $02
    int space = 4;                    // $04 space width
    int spacing = 1;                  // $06 spacing after each glyph
    int line_gap = 1;                 // $08 extra pixels between two text lines
    int margin = 0;                   // $0A left margin
    int top = 0;                      // $0C first line of text
    unsigned flags = 0;               // $12, kText*
    int width = 0;                    // $1C width in tiles
    int height = 0;                   // $1E height in tiles
    std::vector<PlacedGlyph> glyphs;  // in placement order (later glyphs cover earlier ones)
    std::vector<TextChoice> choices;  // text choices until one is selected
};

// Clear the window as in $8CB2F2 (all tiles become the background tile), then reset the write position to
// the margin and first line.
void text_window_clear(TextWindow& w);

// Where the renderer stops.
enum class TextStop : std::uint8_t {
    End,
    Wait85,   // 0x85: wait for a button, then continue in the same window
    Page86,   // 0x86: wait for a button, then clear the window
    Clear87,  // 0x87: clear the window immediately
    Full,     // window full: wait for a button, then clear the window
    // Only with timed: the renderer calls one pass of the main loop ($8EE3EF).
    Pause,  // 0x80 nn tt: pause_frames() passes ($8CA5D1), a button ends it early
    Frame,  // slow text (0x96): one pass after every second glyph drawn ($8CA6C4)
};

// Slow-text toggle in the flags ($12): set after a glyph that yields a pass ($8CA6CC).
constexpr unsigned kTextSlowPhase = 0x200;

// Writes text into a window, step by step until the next stop. Window state persists between texts (the ending texts
// write to the same window in sequence).
class TextWriter {
public:
    // raw: decoded text bytes (text_raw). names: replacements for 0x81/0x82 (boy, dog) and 0xA1-0xA8.
    // timed: also stop at pauses and slow glyphs (TextStop::Pause, TextStop::Frame), as scripts do when writing
    // text over time. Otherwise the writer runs through both without stopping.
    TextWriter(TextWindow& w, const Font& font, std::vector<std::uint8_t> raw, std::array<std::string, 0x30> names = {},
               bool timed = false);
    int pause_frames() const { return pause_; }
    // Runs through the next stop. After End, remains at End.
    TextStop next();
    // Runs through the nth stop (1 = next) or to the end.
    TextStop run(int stops = 1 << 30);

private:
    struct Frame {
        std::vector<std::uint8_t> src;
        std::size_t pos;
    };
    enum class Phase : std::uint8_t { Measure, Render, AfterLine, Done };
    enum class Copy : std::uint8_t { WordDone, LineDone, Resume };

    std::uint8_t at(std::size_t i) const { return i < src_.size() ? src_[i] : 0; }
    int used() const { return (w_.flags & (kTextCenter | kTextRight)) ? 0 : w_.x - w_.margin; }
    int measure_word();
    Copy copy_word();
    std::optional<Copy> copy_control(std::uint8_t c);
    Copy end_of_source();
    bool measure_and_copy();
    bool render_line(TextStop& stop);
    bool after_line(TextStop& stop);
    void draw(std::uint8_t c);
    void draw_control(std::uint8_t c);
    void draw_glyph(int g);

    TextWindow& w_;
    const Font& font_;
    std::array<std::string, 0x30> names_;
    std::vector<std::uint8_t> src_;
    std::size_t pos_ = 0;
    std::vector<Frame> stack_;
    std::vector<std::uint8_t> line_;
    std::size_t k_ = 0;  // position in the line buffer while drawing
    int line_w_ = 0;     // $0E
    int lu_ = 0;         // $0C occupied width of the line
    int pending_ = 0;    // $02 whitespace before the next word
    Phase phase_ = Phase::Measure;
    bool clear_on_resume_ = false;
    bool timed_ = false;
    int pause_ = 0;
};

// Place glyph g at (x, y) as in $8CA960, using w.flags to draw it.
void text_blit(TextWindow& w, const Font& font, int glyph, int x, int y);

// New line like $8CA761 with 0x0A (direct call, not through the renderer): move x to the margin, advance y by line
// height and spacing, including carry from the addition.
void text_newline(TextWindow& w, const Font& font);

// Write text into the window through the nth stop.
TextStop text_draw(TextWindow& w, const Font& font, const std::vector<std::uint8_t>& raw, int stops = 1 << 30);

// $8CBE83: one glyph per cell, centered in cells of line width / cols pixels, with line spacing of
// (height - top) / 4 (name entry character grid, name_chars). Draws nothing without columns.
void text_draw_grid(TextWindow& w, const Font& font, evermore::span<const std::uint8_t> codes, int cols);

// Extract the name-entry character set ($8C:B9B9, 72 codes in grid order, 18 per row).
std::vector<std::uint8_t> name_chars(Bytes rom);

}  // namespace evermore

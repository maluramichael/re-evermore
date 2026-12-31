#pragma once
// Textfenster von Secret of Evermore: Text setzen und zeichnen wie das Spiel (secret-of-evermore-re
// soe/fonts.py TextWindow, docs/text.md), ohne ROM-Code und ohne ROM-Zugriff zur Laufzeit.
//
// The game keeps a structure per window at $7E:034D (fields below with their offsets) and a tile buffer in
// WRAM. TextWindow is the meaningful content: write position, spacing, flags, size, and placed glyphs.
// mit Position, Farbe und Schatten. Die Kacheln im SNES-Format (2bpp, spaltenweise wie der Puffer des Spiels) und
// text/window_snes.h builds VRAM and tilemap positions. The renderer $8CA198 measures word by word, wraps when a word
// no longer fits on the line, and draws the line through $8CA761/$8CA960: glyph in color 1,
// Schatten einen Pixel rechts und einen tiefer in Farbe 2 (0x8F schaltet ihn ab), mit Flag 8 Farbe 3, mit Flag 4
// (0x98) Glyphe 2 und Schatten 1.
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "text/font.h"

namespace evermore {

// Flags der Fensterstruktur ($12).
constexpr unsigned kTextNoShadow = 0x01;
constexpr unsigned kTextBold = 0x02;
constexpr unsigned kTextInverted = 0x04;
constexpr unsigned kTextColor3 = 0x08;
constexpr unsigned kTextCenter = 0x10;
constexpr unsigned kTextRight = 0x20;
constexpr unsigned kTextSlow = 0x40;
constexpr unsigned kTextDone = 0x80;
constexpr unsigned kTextNoWrap = 0x400;
// Kein Flag des Spiels: dieser Eintrag setzt keine Glyphe, sondern stellt den Grund wieder her ($8CACE6), Breite + 1
// times height + 1 pixel, including the shadow from the line above.
constexpr unsigned kTextErase = 0x10000;

// Eine gesetzte Glyphe: Bild, Lage in Pixeln im Fenster, Darstellung (kTextNoShadow, kTextInverted, kTextColor3
// zum Zeitpunkt des Setzens). Fettdruck setzt dieselbe Glyphe zweimal, einen Pixel versetzt.
struct PlacedGlyph {
    Glyph glyph;
    int height = 0, columns = 0;  // der Schrift
    int x = 0, y = 0;
    unsigned style = 0;
};

// Choice answer (0x8A, 0x8B in text): pointer is stored here when selected ($061F).
struct TextChoice {
    int x = 0, y = 0;
    int glyph = 0;  // Zeiger-Glyphe 0x60 bzw. 0x61
};

struct TextWindow {
    int x = 0;                        // $00 Schreibposition in Pixeln
    int y = 0;                        // $02
    int space = 4;                    // $04 Breite des Leerzeichens
    int spacing = 1;                  // $06 Abstand nach jeder Glyphe
    int line_gap = 1;                 // $08 extra pixels between two text lines
    int margin = 0;                   // $0A linker Rand
    int top = 0;                      // $0C erste Textzeile
    unsigned flags = 0;               // $12, kText*
    int width = 0;                    // $1C Breite in Kacheln
    int height = 0;                   // $1E Höhe in Kacheln
    std::vector<PlacedGlyph> glyphs;  // in placement order (later glyphs cover earlier ones)
    std::vector<TextChoice> choices;  // text choices until one is selected
};

// Leert das Fenster wie $8CB2F2 (alle Kacheln werden die Hintergrundkachel): keine Glyphen, Schreibposition auf
// Rand und erste Zeile.
void text_window_clear(TextWindow& w);

// Where the renderer stops.
enum class TextStop : std::uint8_t {
    End,      // Text zu Ende
    Wait85,   // 0x85: wartet auf einen Knopf, danach weiter im selben Fenster
    Page86,   // 0x86: wartet auf einen Knopf, danach wird das Fenster geleert
    Clear87,  // 0x87: Fenster wird sofort geleert
    Full,     // Fenster voll: wartet auf einen Knopf, danach geleert
    // Nur mit timed: hier ruft der Setzer einen Durchlauf der Hauptschleife ($8EE3EF).
    Pause,  // 0x80 nn tt: pause_frames() passes ($8CA5D1), a button ends it early
    Frame,  // langsame Schrift (0x96): ein Durchlauf nach jeder zweiten gezeichneten Glyphe ($8CA6C4)
};

// Wechselbit der langsamen Schrift in den Flags ($12): gesetzt nach einer Glyphe mit Durchlauf ($8CA6CC).
constexpr unsigned kTextSlowPhase = 0x200;

// Writes text into a window, step by step until the next stop. Window state persists between texts (the ending texts
// write to the same window in sequence).
class TextWriter {
public:
    // raw: decoded text bytes (text_raw). names: replacements for 0x81/0x82 (boy, dog) and 0xA1-0xA8.
    // timed: auch an Pausen und langsamen Glyphen anhalten (TextStop::Pause, TextStop::Frame), wie die Skripte
    // Write text over time; otherwise both run without stopping.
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
    bool measure_and_copy();
    bool render_line(TextStop& stop);
    bool after_line(TextStop& stop);
    void draw(std::uint8_t c);

    TextWindow& w_;
    const Font& font_;
    std::array<std::string, 0x30> names_;
    std::vector<std::uint8_t> src_;
    std::size_t pos_ = 0;
    std::vector<Frame> stack_;
    std::vector<std::uint8_t> line_;
    std::size_t k_ = 0;  // Position im Zeilenpuffer beim Zeichnen
    int line_w_ = 0;     // $0E
    int lu_ = 0;         // $0C belegte Breite der Zeile
    int pending_ = 0;    // $02 whitespace before the next word
    Phase phase_ = Phase::Measure;
    bool clear_on_resume_ = false;
    bool timed_ = false;
    int pause_ = 0;
};

// Setzt Glyphe g an (x, y) wie $8CA960, Darstellung nach w.flags.
void text_blit(TextWindow& w, const Font& font, int glyph, int x, int y);

// New line like $8CA761 with 0x0A (direct call, not through the renderer): move x to the margin, advance y by line
// height and spacing, including carry from the addition.
void text_newline(TextWindow& w, const Font& font);

// Einfache Form: Text bis zum n-ten Halt in das Fenster setzen.
TextStop text_draw(TextWindow& w, const Font& font, const std::vector<std::uint8_t>& raw, int stops = 1 << 30);

// $8CBE83: eine Glyphe je Zelle, zentriert in Zellen von Zeilenbreite / cols Pixeln, Zeilenabstand
// (height - top) / 4 (name entry character grid, name_chars). Draws nothing without columns.
void text_draw_grid(TextWindow& w, const Font& font, evermore::span<const std::uint8_t> codes, int cols);

// Zeichensatz der Namenseingabe ($8C:B9B9, 72 Codes in Rasterreihenfolge, 18 je Zeile). Extraktion.
std::vector<std::uint8_t> name_chars(Bytes rom);

}  // namespace evermore

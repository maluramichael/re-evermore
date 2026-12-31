#pragma once
// Textfenster von Secret of Evermore: Text setzen und zeichnen wie das Spiel (secret-of-evermore-re
// soe/fonts.py TextWindow, docs/text.md), ohne ROM-Code und ohne ROM-Zugriff zur Laufzeit.
//
// Das Spiel hält je Fenster eine Struktur ab $7E:034D (Felder unten mit ihrem Offset) und einen Kachelpuffer im
// WRAM. TextWindow ist der Inhalt mit Bedeutung: Schreibposition, Abstände, Flags, Größe und die gesetzten Glyphen
// mit Position, Farbe und Schatten. Die Kacheln im SNES-Format (2bpp, spaltenweise wie der Puffer des Spiels) und
// die Lage im VRAM und in der Tilemap baut text/window_snes.h. Der Setzer $8CA198 misst Wort für Wort, bricht um,
// wenn das Wort nicht mehr in die Zeile passt, und setzt die Zeile über $8CA761/$8CA960: Glyphe in Farbe 1,
// Schatten einen Pixel rechts und einen tiefer in Farbe 2 (0x8F schaltet ihn ab), mit Flag 8 Farbe 3, mit Flag 4
// (0x98) Glyphe 2 und Schatten 1.
#include <array>
#include <cstdint>
#include <optional>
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
// mal Höhe + 1 Pixel, samt der Schatten der Zeile darüber.
constexpr unsigned kTextErase = 0x10000;

// Eine gesetzte Glyphe: Bild, Lage in Pixeln im Fenster, Darstellung (kTextNoShadow, kTextInverted, kTextColor3
// zum Zeitpunkt des Setzens). Fettdruck setzt dieselbe Glyphe zweimal, einen Pixel versetzt.
struct PlacedGlyph {
    Glyph glyph;
    int height = 0, columns = 0;  // der Schrift
    int x = 0, y = 0;
    unsigned style = 0;
};

// Antwort einer Auswahlfrage (0x8A, 0x8B im Text): hier steht der Zeiger, wenn sie gewählt ist ($061F).
struct TextChoice {
    int x = 0, y = 0;
    int glyph = 0;  // Zeiger-Glyphe 0x60 bzw. 0x61
};

struct TextWindow {
    int x = 0;                        // $00 Schreibposition in Pixeln
    int y = 0;                        // $02
    int space = 4;                    // $04 Breite des Leerzeichens
    int spacing = 1;                  // $06 Abstand nach jeder Glyphe
    int line_gap = 1;                 // $08 zusätzliche Zeilen zwischen zwei Textzeilen
    int margin = 0;                   // $0A linker Rand
    int top = 0;                      // $0C erste Textzeile
    unsigned flags = 0;               // $12, kText*
    int width = 0;                    // $1C Breite in Kacheln
    int height = 0;                   // $1E Höhe in Kacheln
    std::vector<PlacedGlyph> glyphs;  // in der Reihenfolge des Setzens (spätere überdecken frühere)
    std::vector<TextChoice> choices;  // Antworten des Textes, bis eine gewählt ist
};

// Leert das Fenster wie $8CB2F2 (alle Kacheln werden die Hintergrundkachel): keine Glyphen, Schreibposition auf
// Rand und erste Zeile.
void text_window_clear(TextWindow& w);

// Wo der Setzer anhält.
enum class TextStop : std::uint8_t {
    End,      // Text zu Ende
    Wait85,   // 0x85: wartet auf einen Knopf, danach weiter im selben Fenster
    Page86,   // 0x86: wartet auf einen Knopf, danach wird das Fenster geleert
    Clear87,  // 0x87: Fenster wird sofort geleert
    Full,     // Fenster voll: wartet auf einen Knopf, danach geleert
    // Nur mit timed: hier ruft der Setzer einen Durchlauf der Hauptschleife ($8EE3EF).
    Pause,  // 0x80 nn tt: pause_frames() Durchläufe ($8CA5D1), ein Knopf beendet sie früher
    Frame,  // langsame Schrift (0x96): ein Durchlauf nach jeder zweiten gezeichneten Glyphe ($8CA6C4)
};

// Wechselbit der langsamen Schrift in den Flags ($12): gesetzt nach einer Glyphe mit Durchlauf ($8CA6CC).
constexpr unsigned kTextSlowPhase = 0x200;

// Setzt einen Text in ein Fenster, Schritt für Schritt bis zum nächsten Halt. Der Zustand des Fensters bleibt
// über Texte hinweg erhalten (die Abspanntexte schreiben nacheinander in dasselbe Fenster).
class TextWriter {
public:
    // raw: entpackte Textbytes (text_raw). names: Ersatztexte für 0x81/0x82 (Junge, Hund) und 0xA1-0xA8.
    // timed: auch an Pausen und langsamen Glyphen anhalten (TextStop::Pause, TextStop::Frame), wie die Skripte
    // Texte über die Zeit setzen; sonst laufen beide ohne Halt durch.
    TextWriter(TextWindow& w, const Font& font, std::vector<std::uint8_t> raw, std::array<std::string, 0x30> names = {},
               bool timed = false);
    int pause_frames() const { return pause_; }
    // Läuft bis zum nächsten Halt. Nach End bleibt es bei End.
    TextStop next();
    // Läuft bis zum n-ten Halt (1 = nächster) oder zum Ende.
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
    std::size_t k_ = 0;  // Position im Zeilenpuffer beim Zeichnen
    int line_w_ = 0;     // $0E
    int lu_ = 0;         // $0C belegte Breite der Zeile
    int pending_ = 0;    // $02 Leerraum vor dem nächsten Wort
    Phase phase_ = Phase::Measure;
    bool clear_on_resume_ = false;
    bool timed_ = false;
    int pause_ = 0;
};

// Setzt Glyphe g an (x, y) wie $8CA960, Darstellung nach w.flags.
void text_blit(TextWindow& w, const Font& font, int glyph, int x, int y);

// Neue Zeile wie $8CA761 mit 0x0A (direkter Aufruf, nicht über den Setzer): x auf den Rand, y um Zeilenhöhe und
// Abstand weiter, samt Übertrag der Addition.
void text_newline(TextWindow& w, const Font& font);

// Einfache Form: Text bis zum n-ten Halt in das Fenster setzen.
TextStop text_draw(TextWindow& w, const Font& font, const std::vector<std::uint8_t>& raw, int stops = 1 << 30);

// $8CBE83: eine Glyphe je Zelle, zentriert in Zellen von Zeilenbreite / cols Pixeln, Zeilenabstand
// (Höhe - top) / 4 (Zeichenraster der Namenseingabe, name_chars). Ohne Spalten zeichnet es nichts.
void text_draw_grid(TextWindow& w, const Font& font, evermore::span<const std::uint8_t> codes, int cols);

// Zeichensatz der Namenseingabe ($8C:B9B9, 72 Codes in Rasterreihenfolge, 18 je Zeile). Extraktion.
std::vector<std::uint8_t> name_chars(Bytes rom);

}  // namespace evermore

#pragma once
// Textfenster von Secret of Evermore: Text setzen und zeichnen wie das Spiel (secret-of-evermore-re
// soe/fonts.py TextWindow, docs/text.md), ohne ROM-Code.
//
// Das Spiel hält je Fenster eine Struktur ab $7E:034D (Felder unten mit ihrem Offset) und einen Kachelpuffer im
// WRAM, den es unverändert ins VRAM kopiert: 2bpp-Kacheln spaltenweise (erst alle Zeilen der ersten
// Kachelspalte, dann die nächste), ab der Kachel vram_word / 8. Der Setzer $8CA198 misst Wort für Wort, bricht
// um, wenn das Wort nicht mehr in die Zeile passt, und zeichnet die Zeile über $8CA761/$8CA960: Glyphe in Farbe
// 1, Schatten einen Pixel rechts und einen tiefer in Farbe 2 (0x8F schaltet ihn ab), mit Flag 8 Farbe 3, mit
// Flag 4 (0x98) Glyphe 2 und Schatten 1. Die Tilemap baut $8CB0A0, den Rahmen $8CBA0E.
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "text/font.h"

namespace evermore {

constexpr int kTextMapWord = 0x0800;               // BG-Tilemap der Fenster im VRAM (Wortadresse), Spiegel $7F:C800
constexpr std::uint16_t kBorderTile = 0x0BF0;      // Rahmen: 0BF0 links oben ... 0BF7 rechts unten, Palette 2

struct TextWindow {
    int x = 0;                 // $00 Schreibposition in Pixeln
    int y = 0;                 // $02
    int space = 4;             // $04 Breite des Leerzeichens
    int spacing = 1;           // $06 Abstand nach jeder Glyphe
    int line_gap = 1;          // $08 zusätzliche Zeilen zwischen zwei Textzeilen
    int margin = 0;            // $0A linker Rand
    int top = 0;               // $0C erste Textzeile
    unsigned flags = 0;        // $12: 1 ohne Schatten, 2 fett, 4 invertiert, 8 Farbe 3, 0x10 zentriert,
                               //      0x20 rechtsbündig, 0x40 langsam, 0x80 Text fertig, 0x400 kein Umbruch
    int map_row = 0;           // $14 Tilemap-Zeile der linken oberen Kachel
    int map_col = 0;           // $16 Tilemap-Spalte
    int vram_word = 0;         // $1A Wortadresse der ersten Kachel
    int width = 0;             // $1C Breite in Kacheln
    int height = 0;            // $1E Höhe in Kacheln
    int pattern = 0x1F64;      // $26 Hintergrundkachel, Offset in Bank $C4 (0x1F64: 16 Nullbytes, leer)
    std::uint16_t attr = 0;    // $28 zusätzliche Bits der Tilemap-Einträge (Palette, Spiegelung)
    std::vector<std::uint8_t> tiles;  // Kachelpuffer, 16 * width * height Byte, so wie im VRAM
};

// Leert das Fenster wie $8CB2F2: jede Kachel wird die Hintergrundkachel, Schreibposition auf Rand und erste Zeile.
void text_window_clear(TextWindow& w, Bytes rom);

// Wo der Setzer anhält.
enum class TextStop : std::uint8_t {
    End,      // Text zu Ende
    Wait85,   // 0x85: wartet auf einen Knopf, danach weiter im selben Fenster
    Page86,   // 0x86: wartet auf einen Knopf, danach wird das Fenster geleert
    Clear87,  // 0x87: Fenster wird sofort geleert
    Full,     // Fenster voll: wartet auf einen Knopf, danach geleert
};

// Setzt einen Text in ein Fenster, Schritt für Schritt bis zum nächsten Halt. Der Zustand des Fensters bleibt
// über Texte hinweg erhalten (die Abspanntexte schreiben nacheinander in dasselbe Fenster).
class TextWriter {
public:
    // raw: entpackte Textbytes (text_raw). names: Ersatztexte für 0x81/0x82 (Junge, Hund) und 0xA1-0xA8.
    TextWriter(TextWindow& w, const Font& font, Bytes rom, std::vector<std::uint8_t> raw,
               std::array<std::string, 0x30> names = {});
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

    std::uint8_t at(std::size_t i) const { return i < src_.size() ? src_[i] : 0; }
    int used() const { return (w_.flags & 0x30) ? 0 : w_.x - w_.margin; }
    void draw(std::uint8_t c);
    void blit(int glyph, int x, int y);

    TextWindow& w_;
    const Font& font_;
    Bytes rom_;
    std::array<std::string, 0x30> names_;
    std::vector<std::uint8_t> src_;
    std::size_t pos_ = 0;
    std::vector<Frame> stack_;
    std::vector<std::uint8_t> line_;
    std::size_t k_ = 0;          // Position im Zeilenpuffer beim Zeichnen
    int line_w_ = 0;             // $0E
    int lu_ = 0;                 // $0C belegte Breite der Zeile
    int pending_ = 0;            // $02 Leerraum vor dem nächsten Wort
    Phase phase_ = Phase::Measure;
    bool clear_on_resume_ = false;
};

// Zeichnet Glyphe g an (x, y) in den Kachelpuffer wie $8CA960 (Schatten und Farben nach w.flags).
void text_blit(TextWindow& w, const Font& font, int glyph, int x, int y);

// Neue Zeile wie $8CA761 mit 0x0A (direkter Aufruf, nicht über den Setzer): x auf den Rand, y um Zeilenhöhe und
// Abstand weiter, samt Übertrag der Addition.
void text_newline(TextWindow& w, const Font& font);

// Einfache Form: Text bis zum n-ten Halt in das Fenster setzen.
TextStop text_draw(TextWindow& w, const Font& font, Bytes rom, const std::vector<std::uint8_t>& raw, int stops = 1 << 30);

// $8CBE83: eine Glyphe je Zelle, zentriert in Zellen von Zeilenbreite / cols Pixeln, Zeilenabstand
// (Höhe - top) / 4 (Zeichenraster der Namenseingabe, name_chars).
void text_draw_grid(TextWindow& w, const Font& font, std::span<const std::uint8_t> codes, int cols);

// Zeichensatz der Namenseingabe ($8C:B9B9, 72 Codes in Rasterreihenfolge, 18 je Zeile).
std::vector<std::uint8_t> name_chars(Bytes rom);

// Schreibt die Kacheln des Fensters an vram_word * 2 ins VRAM (64 KiB, Byteadressen).
void text_window_upload(const TextWindow& w, std::span<std::uint8_t> vram);
// Tilemap-Einträge des Fensters wie $8CB0A0: (vram_word >> 3 | 0x2000 | attr) + Spalte * Höhe + Zeile an
// (map_row + Zeile, map_col + Spalte) der 32x32-Tilemap bei map_word.
void text_window_tilemap(const TextWindow& w, std::span<std::uint8_t> vram, int map_word = kTextMapWord);
// Rahmen wie $8CBA0E um das Rechteck (col, row, cols, rows), Rahmen eingeschlossen. selected: hervorgehobener
// Rahmen wie $8CBA8C (Lademenü), dieselben Kacheln gespiegelt und vertauscht, Eintrag $CBF7 - Teil statt $0BF0 + Teil.
void text_border(std::span<std::uint8_t> vram, int col, int row, int cols, int rows, int map_word = kTextMapWord,
                 bool selected = false);
// Rahmen genau um das Fenster (eine Kachel außen herum).
void text_window_border(const TextWindow& w, std::span<std::uint8_t> vram, int map_word = kTextMapWord);

}  // namespace evermore

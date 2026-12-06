#pragma once
// Namenseingabe als Szene (Slice 1, Schritt S4, docs/plan.md): "Enter Character Name" mit Zeichenraster, Cursor,
// Löschen, Ende, wie das Spiel sie nach START im Titel mit leerem Spielstand oder nach "New Game" im Lademenü zeigt
// (Junge). Den Hund benennt das Spiel nicht hier, sondern später über ein Event-Skript (Skriptbefehl bei $8CE5A2,
// Puffer $7E:2234, nach dem Vorspann): Who::Dog setzt nur den Vorgabenamen und ist nicht gegen das Orakel geprüft.
//
// Herleitung am Spielcode (secret-of-evermore-re docs/text.md, Abschnitt "Name entry"):
//   $808C02  Titel ohne Spielstand: $808CAD (Schrift 0, Fenstersystem $8CAED7, Menübild $8CBB0A), $8D8000
//            (Rahmen, vier Fenster, Texte, Zeichenraster), Einblenden ($0B83 = $800F), $8D824F (Eingabe)
//   $8CBBE4  Eingabeschleife: Cursor-Sprites ($9080CE, Metasprites $CD:335A und $CD:3353), Tasten mit
//            Wiederholung $808838 (erst sofort, nach 15 Bildern alle 5), links/rechts/hoch/runter im 18x4-Raster
//            mit Umlauf, B setzt das Zeichen unter dem Cursor (0x7F löscht, 0x7E beendet), Y löscht, START beendet.
//   $8D824F  leerer Name beim Beenden: Mosaik-Blinken ($8CBF53, $2106 = $1F..$5F..$00) und weiter eingeben.
//
// Bildnummern wie im Orakel und in tests/test_title.cpp: F = ppu.frameCount am Bildanfang, state() ist der Stand am
// Anfang von Bild F. Eingabe: buttons(F) ist, was der Controller beim Abfragen in Bild F hält (Bitmaske wie $4218:
// B 0x8000, Y 0x4000, Select 0x2000, Start 0x1000, hoch 0x0800, runter 0x0400, links 0x0200, rechts 0x0100,
// A 0x0080, X 0x0040, L 0x0020, R 0x0010). Das Spiel wertet sie im nächsten Bild aus, sichtbar zwei Bilder später.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "scene/ppu_writer.h"
#include "text/font.h"
#include "text/window.h"

namespace evermore {

// Ein Teil eines Metasprites (secret-of-evermore-re docs/sprites.md "Metasprite format").
struct SpriteChunk {
    std::uint8_t flags = 0;  // Bit 0: 16x16-Block, sonst 8x8
    int x = 0, y = 0;
    std::uint16_t block = 0;
};

struct NameEntryData {
    Font font;                                  // Schrift 0
    std::vector<std::uint8_t> chars;            // Zeichenraster $8C:B9B9
    std::vector<std::uint8_t> title_text;       // $C5:2065 "Enter Character Name"
    std::vector<std::uint8_t> help_text;        // $C5:207A
    std::vector<std::uint8_t> default_boy;      // $C5:0711 (leer)
    std::vector<std::uint8_t> default_dog;      // $C5:0712 (leer, Skriptaufruf); "The Dog" steht bei $C5:0713
    std::array<std::uint8_t, 16> win_pattern{}; // Hintergrundkachel der Fenster, $C4:1F64
    std::vector<std::uint8_t> pattern_tiles;    // $C4:1FF4, 0xA0 Byte -> VRAM-Wort $0B80 (Fenstermuster 0)
    std::vector<std::uint8_t> pattern_tiles2;   // $C4:2054, 0x10 Byte -> VRAM-Wort $1F40
    std::vector<std::uint8_t> border_tiles;     // $C4:2534, 0x80 Byte -> VRAM-Wort $1F80 (Kacheln $3F0-$3F7)
    std::vector<std::uint8_t> bg1_chr;          // $C4:25B4, 0x1000 Byte -> VRAM-Wort $2000 (8bpp)
    std::vector<std::uint8_t> bg1_map;          // $C4:3634, 0x700 Byte -> VRAM-Wort $0000
    std::vector<std::uint8_t> pal_text;         // $C4:24E4, Farben 0-3
    std::vector<std::uint8_t> pal_pattern;      // $C4:24C4, Farben 4-7 ($8C:B03B[0])
    std::vector<std::uint8_t> pal_border;       // $C4:252C, Farben 8-11
    std::vector<std::uint8_t> pal_bg1;          // $C4:35B4, Farben 32-95
    std::vector<std::uint8_t> pal_obj;          // $90:A8D2, Farben 0xB1-0xBF (OBJ-Palette 3, $90CFDB)
    std::vector<SpriteChunk> grid_cursor;       // Metasprite $CD:335A
    std::vector<SpriteChunk> name_cursor;       // Metasprite $CD:3353
    std::vector<std::vector<std::uint8_t>> grid_blocks;  // Grafik der vier 8x8-Blöcke (je 32 Byte)
    std::vector<std::uint8_t> name_block;                // Grafik des 16x16-Blocks (128 Byte)
};

// Liest die Daten aus der kopflosen Europa-ROM. Wirft bei zu kurzer oder kaputter ROM.
NameEntryData extract_name_entry(Bytes rom);

// Gemeinsam mit dem Lademenü (scene/load_menu): beide Bilder baut das Spiel auf derselben Grundlage ($808CAD).
// Grundlage: Fenstersystem $8CAED7 (Kacheln $3FE/$3FF, Textfarben, Fenstermuster) und Menübild $8CBB0A (Register,
// BG1-Hintergrund, Rahmenkacheln, Paletten).
void menu_base_setup(const NameEntryData& d, PpuState& ppu, PpuRegWriter& w);
// $8CB3B2 füllt den Tilemap-Spiegel über die Mode-7-Multiplikation und hinterlässt diese Registerwerte.
void menu_fill_multiply(PpuRegs& r, PpuRegWriter& w);
// Leeres Fenster mit der Fensterstruktur des Spiels: Tilemap-Zeile, -Spalte, Größe in Kacheln, VRAM-Wort, erste
// Textzeile, Zeilenabstand; Leerzeichen 4, Abstand 1, Rand 0, Kacheln mit dem Fenstermuster gefüllt.
TextWindow menu_window(const NameEntryData& d, int row, int col, int width, int height, int vram_word, int top,
                       int line_gap);

class NameEntryScene {
public:
    enum class Who : std::uint8_t { Boy, Dog };

    // first_frame: Bild, in dem das Spiel die Namenseingabe aufbaut (nach dem Titel: das Bild nach dem
    // Ausblenden, im Orakel 2173). start: Bildzustand am Anfang dieses Bildes (Ende der vorigen Szene).
    // Woher: aus dem Titel ($808C02: Grundlage $808CAD, $8D8000, Musik, Sprites und Einblenden kSpritesAfter Bilder
    // nach dem Aufbau) oder aus dem Lademenü mit "New Game" ($8DCBB3: nur $8CB3B2 und $8D8000, die Grundlage und
    // die Textpalette des Menüs bleiben, keine Musik, kSpritesAfterMenu).
    enum class From : std::uint8_t { Title, LoadMenu };

    NameEntryScene(const NameEntryData& data, Bytes rom, const PpuState& start, int first_frame, Who who = Who::Boy,
                   From from = From::Title);

    int frame() const { return frame_; }
    const PpuState& state() const { return ppu_; }
    // Ein Bild weiter. buttons: was der Controller beim Abfragen im laufenden Bild hält.
    void step(std::uint16_t buttons);
    // Fertig: das Bild ist ausgeblendet, die nächste Szene (Vorspann) übernimmt ab frame().
    bool done() const { return done_; }
    // Eingegebener Name (Zeichencodes), wie im Puffer $7E:2210 bzw. $7E:2234.
    const std::vector<std::uint8_t>& name() const { return name_; }
    int cursor() const { return cursor_; }
    // Geräusch, das das Spiel in diesem Bild auslöst ($8C8662), 0 wenn keins: 0x03 Cursor, 0x40 Zeichen,
    // 0x3F löschen, 0x12 fertig.
    int sound() const { return sound_; }

    // Takt, gemessen am Orakel (Mesen, Europa-ROM, PAL): der Aufbau läuft im ersten Bild, Sprites und Einblenden
    // folgen kSpritesAfter Bilder später (das Spiel lädt dazwischen die Musik), Ausblenden nach dem Ende.
    static constexpr int kSpritesAfter = 100;
    static constexpr int kSpritesAfterMenu = 13;

private:
    struct Shadows {
        std::uint8_t inidisp = 0x8F;
        std::array<std::uint16_t, 4> hofs{}, vofs{};
        std::uint8_t w12sel = 0, w34sel = 0, wobjsel = 0;
    };

    void nmi_copy();
    void setup_frame();
    void compose_sprites();
    void create_sprites();
    void emit(const std::vector<SpriteChunk>& ms, int x, int y, int& slot_index, bool& any_in_group1);
    void add_char(std::uint8_t c);
    void delete_char();
    void upload_name_window();

    const NameEntryData& d_;
    Bytes rom_;
    Who who_;
    PpuState ppu_;
    PpuRegWriter writer_;
    Shadows sh_;
    int frame_ = 0;
    int first_ = 0;
    From from_ = From::Title;

    TextWindow name_win_;
    std::vector<std::uint8_t> name_;
    int cursor_ = 0x47;              // $03DB, Startwert $47 (OK)
    int anim_ = 0;                   // Bildzähler der Blinkschleife des Namenscursors
    std::uint16_t held_prev_ = 0;    // $0345
    int repeat_ = 15;                // $0343
    bool sprites_on_ = false;
    int fade_in_ = 0;                // Helligkeit beim Einblenden, 0 = aus
    int finish_frame_ = -1;          // Bild, in dem das Ende ausgewertet wurde
    int flash_frame_ = -1;           // Bild, in dem START mit leerem Namen ausgewertet wurde (Mosaik-Blinken)
    bool done_ = false;
    int sound_ = 0;
    std::uint16_t pending_ = 0;      // im letzten Bild abgefragte Tasten, wertet das Spiel jetzt aus
};

}  // namespace evermore

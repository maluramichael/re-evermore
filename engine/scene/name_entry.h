#pragma once
// Namenseingabe (Slice 1, Schritt S4, docs/plan.md): "Enter Character Name" mit Zeichenraster, Cursor, Löschen,
// Ende, wie das Spiel sie nach START im Titel mit leerem Spielstand oder nach "New Game" im Lademenü zeigt (Junge).
// Den Hund benennt das Spiel nicht hier, sondern später über ein Event-Skript (Skriptbefehl bei $8CE5A2, Puffer
// $7E:2234, nach dem Vorspann): Who::Dog setzt nur den Vorgabenamen und ist nicht gegen das Orakel geprüft.
//
// Herleitung am Spielcode (secret-of-evermore-re docs/text.md, Abschnitt "Name entry and load menu screens"):
//   $808C02  Titel ohne Spielstand: $808CAD (Schrift 0, Fenstersystem $8CAED7, Menübild $8CBB0A), $8D8000
//            (Rahmen, vier Fenster, Texte, Zeichenraster), Einblenden ($0B83 = $800F), $8D824F (Eingabe)
//   $8CBBE4  Eingabeschleife: Cursor-Sprites ($9080CE, Metasprites $CD:335A und $CD:3353), Tasten mit
//            Wiederholung $808838, links/rechts/hoch/runter im 18x4-Raster mit Umlauf, B setzt das Zeichen unter dem
//            Cursor (0x7F löscht, 0x7E beendet), Y löscht, START beendet.
//   $8D824F  leerer Name beim Beenden: Mosaik-Blinken ($8CBF53) und weiter eingeben.
//
// Diese Datei hält den Zustand mit Bedeutung (Name, Cursor, Namensfenster, Blinken, Helligkeit); das Bild im
// SNES-Format baut scene/name_entry_snes.h daraus.
//
// Bildnummern wie im Orakel und in tests/test_title.cpp: F = ppu.frameCount am Bildanfang. step(buttons) bekommt,
// was der Controller beim Abfragen im laufenden Bild hält; das Spiel wertet es im nächsten Bild aus.
#include <array>
#include <cstdint>
#include <vector>

#include "codec/codecs.h"
#include "scene/pad.h"
#include "scene/snes_frame.h"
#include "text/font.h"
#include "text/window.h"
#include "text/window_snes.h"

namespace evermore {

// Ein Teil eines Metasprites (secret-of-evermore-re docs/sprites.md "Metasprite format").
struct SpriteChunk {
    std::uint8_t flags = 0;  // Bit 0: 16x16-Block, sonst 8x8
    int x = 0, y = 0;
    std::uint16_t block = 0;
};

// $8CBF53: Bilder des Mosaik-Blinkens (leerer Name, leerer Platz im Lademenü).
constexpr int kMenuFlashSteps = 10;

constexpr int kNameGridCols = 18;
constexpr int kNameGridCells = 72;

constexpr std::uint32_t kNameTitleText = 0xC52065;  // "Enter Character Name"
constexpr std::uint32_t kNameHelpText = 0xC5207A;

struct NameEntryData {
    Font font;                                           // Schrift 0
    std::vector<std::uint8_t> chars;                     // Zeichenraster $8C:B9B9, genau kNameGridCells Codes
    std::vector<std::uint8_t> title_text;                // $C5:2065 "Enter Character Name"
    std::vector<std::uint8_t> help_text;                 // $C5:207A
    std::vector<std::uint8_t> default_boy;               // $C5:0711 (leer)
    std::vector<std::uint8_t> default_dog;               // $C5:0712 (leer, Skriptaufruf); "The Dog" steht bei $C5:0713
    WindowPattern win_pattern{};                         // Hintergrundkachel der Fenster, $C4:1F64
    WindowBaseData window_base;                          // Fenstermuster 0 und Textfarben (scene/snes_frame.h)
    std::vector<std::uint8_t> border_tiles;              // $C4:2534, 0x80 Byte -> VRAM-Wort $1F80 (Kacheln $3F0-$3F7)
    std::vector<std::uint8_t> bg1_chr;                   // $C4:25B4, 0x1000 Byte -> VRAM-Wort $2000 (8bpp)
    std::vector<std::uint8_t> bg1_map;                   // $C4:3634, 0x700 Byte -> VRAM-Wort $0000
    std::vector<std::uint8_t> pal_menu_text;             // $C4:2524, Farben 0-3 im Lademenü und in der Ladefrage
    std::vector<std::uint8_t> pal_border;                // $C4:252C, Farben 8-11
    std::vector<std::uint8_t> pal_bg1;                   // $C4:35B4, Farben 32-95
    std::vector<std::uint8_t> pal_obj;                   // $90:A8D2, Farben 0xB1-0xBF (OBJ-Palette 3, $90CFDB)
    std::vector<SpriteChunk> grid_cursor;                // Metasprite $CD:335A
    std::vector<SpriteChunk> name_cursor;                // Metasprite $CD:3353
    std::vector<std::vector<std::uint8_t>> grid_blocks;  // Grafik der vier 8x8-Blöcke (je 32 Byte)
    std::vector<std::uint8_t> name_block;                // Grafik des 16x16-Blocks (128 Byte)
};

// Liest die Daten aus der kopflosen Europa-ROM. Wirft bei zu kurzer oder kaputter ROM (Extraktionsgrenze).
NameEntryData extract_name_entry(Bytes rom);

// Leeres Fenster mit der Fensterstruktur des Spiels: Größe in Kacheln, erste Textzeile, Zeilenabstand; Leerzeichen
// 4, Abstand 1, Rand 0 (gemeinsam mit dem Lademenü).
TextWindow menu_window(int width, int height, int top, int line_gap);

class NameEntryState {
public:
    enum class Who : std::uint8_t { Boy, Dog };
    // Woher: aus dem Titel ($808C02: Grundlage $808CAD, $8D8000, Musik, Sprites und Einblenden kSpritesAfter Bilder
    // nach dem Aufbau) oder aus dem Lademenü mit "New Game" ($8DCBB3: nur $8CB3B2 und $8D8000, die Grundlage und
    // die Textpalette des Menüs bleiben, keine Musik, kSpritesAfterMenu). Aus dem Feld (NAME_INPUT $7F, $8CE57B):
    // Menübild $8CBB0A und $8D8000 auf der Karte, wie aus dem Lademenü getaktet.
    enum class From : std::uint8_t { Title, LoadMenu, Field };

    // Takt, gemessen am Orakel (Mesen, Europa-ROM, PAL).
    static constexpr int kSpritesAfter = 100;
    static constexpr int kSpritesAfterMenu = 13;
    // Namensfenster $7E:0379: 13x2 Kacheln, erste Textzeile 2.
    static constexpr int kNameWinWidth = 13, kNameWinHeight = 2, kNameWinTop = 2;

    // name: was schon im Namensfeld steht (nach dem Game Over der bisherige Name), leer: die Vorgabe der ROM.
    NameEntryState(const NameEntryData& data, int first_frame, Who who, From from,
                   const std::vector<std::uint8_t>& name = {});
    NameEntryState(NameEntryData&&, int, Who, From,
                   const std::vector<std::uint8_t>& = {}) = delete;  // hält eine Referenz auf die Daten

    // Ein Bild weiter; buttons: im laufenden Bild abgefragt.
    void step(std::uint16_t buttons);

    int frame() const { return frame_; }
    int first_frame() const { return first_; }
    From from() const { return from_; }
    bool done() const { return done_; }
    // Eingegebener Name (Zeichencodes), wie im Puffer $7E:2210 bzw. $7E:2234.
    const std::vector<std::uint8_t>& name() const { return name_; }
    const TextWindow& name_window() const { return name_win_; }
    // Zählt jede Änderung am Bild des Namensfensters (Glyphen; die Ausgabe lädt es dann neu). Ein gelöschtes
    // Leerzeichen bewegt nur die Schreibposition und zählt nicht.
    int name_revision() const { return name_revision_; }
    int cursor() const { return cursor_; }  // Rasterzelle 0-71
    // Cursor-Sprites angelegt (ab dem Einblenden), sichtbar (nicht beim Blinken und nach dem Ende), Namenscursor
    // in diesem Bild an (blinkt 16 Bilder an, 16 aus).
    bool cursors_created() const { return cursors_created_; }
    bool cursors_visible() const { return cursors_created_ && flash_frame_ < 0 && finish_frame_ < 0; }
    bool name_cursor_on() const { return name_cursor_on_; }
    // Mosaik-Blinken: Schritt 1 bis kMenuFlashSteps, 0 = aus.
    int flash_step() const { return flash_step_; }
    // Helligkeit 0-15, blank: Zwangsaustastung.
    int brightness() const { return brightness_; }
    bool blank() const { return blank_; }
    // Geräusch, das das Spiel in diesem Bild auslöst ($8C8662), 0 wenn keins: 0x03 Cursor, 0x40 Zeichen,
    // 0x3F löschen, 0x12 fertig.
    int sound() const { return sound_; }

private:
    void create_cursors();
    void tick_blink();
    void handle(std::uint16_t act);
    void move(std::uint16_t act);
    void add_char(std::uint8_t c);
    void delete_char();
    void step_brightness(int f);

    const NameEntryData& d_;
    From from_;
    int frame_ = 0;
    int first_ = 0;
    std::vector<std::uint8_t> name_;
    TextWindow name_win_;
    int name_revision_ = 0;
    int cursor_ = 0x47;  // $03DB, Startwert $47 (OK)
    int blink_ = 0;      // Bildzähler der Blinkschleife des Namenscursors
    bool name_cursor_on_ = false;
    KeyRepeat repeat_{kPadDirections | Pad::B | Pad::Y | Pad::Start};  // $DF00
    bool cursors_created_ = false;
    int fade_in_ = 0;        // nächste Helligkeit beim Einblenden, 0 = aus
    int finish_frame_ = -1;  // Bild, in dem das Ende ausgewertet wurde
    int flash_frame_ = -1;   // Bild, in dem START mit leerem Namen ausgewertet wurde
    int flash_step_ = 0;
    int brightness_ = 0;
    bool blank_ = true;
    bool done_ = false;
    int sound_ = 0;
    std::uint16_t pending_ = 0;  // im letzten Bild abgefragte Tasten, wertet das Spiel jetzt aus
};

}  // namespace evermore

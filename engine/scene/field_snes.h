#pragma once
// SNES-Ausgabe der Kartenszene: macht aus dem Feldzustand (scene/field) VRAM, CGRAM und BG-Register so, wie das
// Spiel sie hält. Alles hier dient der Byte-Gleichheit mit dem Original und gibt es in einer Ausgabe ohne SNES-
// Grenzen nicht: Tilemaps als 32x32-Ringe mit Nachladen einer Zeile und Spalte je Bild ($9098FF) über WRAM-Puffer,
// Bank $7F mit den Resten früherer Karten, die DMA- und Wortwarteschlangen bis zum NMI, das Tilemap-Budget der
// Objektstempel.
//
// VRAM: BG-Zeichen ab Byte $4000, Tilemap BG1 ab $0000, BG2 ab $0800 (je 32x32 Einträge zu 16x16 Pixeln), HUD auf
// BG3 (Tilemap $1000, Zeichen $3E9-$3FD). CGRAM: Zeilen 1 bis 7, mit HUD 8-15.
#include <array>
#include <cstdint>
#include <utility>
#include <vector>
#include "core/span.h"
#include "re/optional.h"

#include "gfx/ppu.h"
#include "gfx/wide_layout.h"
#include "scene/field.h"

namespace evermore {

// Was beim Kartenwechsel im WRAM stehen bleibt und in VRAM landet:
// - Bank $7F: der Lader schreibt nur Zeigertabelle ($7F0000, w*h Wörter), Stempel (8-Byte-Sätze BG1, BG2,
//   Kollision, 0) und einen vorbelegten Satz; am unteren Kartenrand lesen Füllen und Streaming über das Raster
//   hinaus und bekommen Sätze früherer Karten.
// - Die Streaming-Puffer: geschrieben wird immer die ganze Zeile bzw. Spalte, der Teil außerhalb der neuen
//   Einträge ist alter Inhalt, auch von der vorigen Karte.
// Die Kette beginnt beim Titel (Karte 97, gleiche Füll- und Streamingroutinen) mit Nullen (Mesen mit RAM-Startzustand
// Nullen; die Hardware hat Zufall).
struct FieldCarry {
    std::vector<std::uint8_t> bank7f;  // leer = Nullen
    std::array<std::array<std::uint16_t, 32>, 2> row_buffer{}, col_buffer{};
};

// Übergabe aus einem WRAM-Abzug (128 KB, $7E0000 bei 0): Bank $7F und die Streaming-Puffer.
FieldCarry carry_from_wram(evermore::span<const std::uint8_t> wram);
// Umkehrung: schreibt die Übergabe an dieselben Stellen eines WRAM-Abbilds (128 KB). Eine leere Bank $7F bleibt, wie
// sie ist.
void carry_to_wram(const FieldCarry& carry, evermore::span<std::uint8_t> wram);

// HUD-Grafik: $CF86E6 lädt die Zeichen $3E9-$3FE nach VRAM $3E90 ($C4:3D44) und CGRAM 8-15 ($C4:3EA4); den Kasten
// (10x3 Einträge, Vorlage $CF8000) zeichnet $CF9133. Zeichen $3FE überschreibt danach ein anderer Teil des Spiels
// (in allen Prüfpunkten $00 oder $FF), er fehlt hier.
struct HudAssets {
    std::vector<std::uint8_t> chars;        // Zeichen $3E9-$3FD, 0x150 Byte, 2 bpp
    std::array<std::uint16_t, 8> colors{};  // CGRAM 8-15 (BG3-Paletten 2 und 3)
    std::array<std::uint16_t, 30> box{};    // Zeile für Zeile
};
HudAssets read_hud_assets(evermore::span<const std::uint8_t> rom);
// Kasten mit Lebenspunkten wie $CF9150: hp rechtsbündig vor dem "/", max_hp linksbündig dahinter, Ziffern ohne
// führende Nullen ($80870C). Geprüft sind zweistellige Werte (30/30). Die Mittelzeile zeigt $2BFF wie in den
// Prüfpunkten; den Balken darunter zeichnen Sprites.
std::array<std::uint16_t, 30> hud_box(const HudAssets& hud, int hp, int max_hp);

// Die acht Einträge der Ladezeile ($8F8AC1-$8F8B99): Rahmen mit rechtsbündigen Prozent, oder voll durchgezogen.
// Der Kasten ohne Lebenspunkte, mit leerer Ladezeile.
std::array<std::uint16_t, 30> hud_frame(const HudAssets& hud);
std::array<std::uint16_t, 8> hud_charge_entries(bool solid, int percent);

class FieldSnes {
public:
    // carry: Stand der vorigen Karte (carry()), beim ersten Laden leer. vram_before (64 KB, optional): VRAM vor
    // dem Laden; dann kommt wie im Original Block 3 als Zwischenspeicher nach $4000 und nur die Slots darüber,
    // Lücken behalten Block 3 bzw. den alten Inhalt. Ohne vram_before: die Zeichen aus Room::chars, Lücken 0.
    explicit FieldSnes(const Field& field, FieldCarry carry = {}, evermore::span<const std::uint8_t> vram_before = {});
    FieldCarry carry() const { return {bank7f_, row_buffer, col_buffer}; }
    void set_hud_assets(const HudAssets& hud) { hud_assets_ = hud; }

    // Ablauf eines Spielbilds wie im Original ($90983E): nmi() überträgt, was das vorige Bild in die Warteschlangen
    // gestellt hat; dann die Feldlogik (Field::tick_*), stream(), stamp() und sync(). Am Ende eines Bilds zeigt die
    // PPU also noch den Stand vor den Takten dieses Bilds.
    void nmi();
    // Spiegel der BG3-Tilemap ($7F:C800, höchstens 2 KB), den die Textanzeige führt. Er liegt in Bank $7F, und Füllen
    // und Streaming lesen ihn mit, wo eine Zelle unter dem Kartenrand dorthin zeigt (Karte 70: Zelle (36, 51) auf
    // $7F:CC60). Vor fill() und stream() aufrufen.
    void set_window_mirror(evermore::span<const std::uint8_t> rows);
    // Rückweg aus einem Menübild ($9092CC) auf dessen VRAM: Grafikslots und laufende Kachelbilder neu ($909350,
    // $90A146), Tilemaps ganz neu. Zwischen den Slots bleiben die Zeichen des Menüs stehen.
    void reload(const Field& field, evermore::span<const std::uint8_t> menu_vram);
    // Der Flug hat das ganze VRAM ($80BC5A) und CGRAM ab Farbe 16 ($90CBCD) gelöscht; was noch zur Übertragung
    // anstand, ist verworfen.
    void clear_for_flight();
    // Tilemaps ganz neu ($90937E/$9093AF) bzw. eine Zeile und eine Spalte nachladen ($9098FF), nach der Lage der
    // Ebenen im Feld.
    void fill(const Field& field);
    void stream(const Field& field);
    // Laufenden Objektstempel weiterführen ($90A4AB): geänderte Zellen im Fenster kommen in die Wortwarteschlange,
    // höchstens etwa elf Wörter je Bild ($1170).
    void stamp(Field& field);
    // Bildwechsel der Kachelanimation und geänderte Farben in die Warteschlangen stellen.
    void sync(const Field& field);
    // Andere BG-Farben (Ringmenü: abgedunkelt und zurück) ab Farbe first in die CGRAM-Warteschlange.
    void queue_colors(int first, evermore::span<const std::uint16_t> colors);
    // Scrollregister wie im NMI aus den Schatten übernehmen (vor den Takten des Bildes aufrufen): write() zeigt dann
    // den Stand vom Bildanfang, passend zu den Tilemaps, die das Nachladen des Vorbilds im NMI geschrieben hat. Ohne
    // Aufruf zeigt write() den Stand nach den Takten (Titel, Vorspann). Geprüft mit der Spielerfigur
    // (tests/test_movement.cpp).
    void latch_scroll(const Field& field);

    // VRAM ($0000-$0FFF Tilemaps, $4000-$BFFF Zeichen), CGRAM 16-127 und die BG-Register; mit HUD dazu dessen
    // Zeichen, CGRAM 8-15, die Kasten-Einträge der BG3-Tilemap und BG3 auf dem Hauptschirm. Den Rest von BG3
    // (Textfenster) schreibt die Textanzeige.
    void write(const Field& field, PpuState& s) const;
    // Ganzes Bild einer Kartenansicht ohne Skripte, Figuren und Textanzeige (Entwicklerablauf, engine/game): wie
    // write(), dazu Anzeige an mit voller Helligkeit, alle Sprites unter dem Bild, Farbzeile 0 der Karte und ohne HUD
    // nur BG1 und BG2 auf den Schirmen (BG3 hätte keinen gültigen Inhalt). Nicht gegen das Orakel geprüft: im Spiel
    // gibt es diese Ansicht nicht.
    void write_view(const Field& field, PpuState& s) const;

    // Breitbild (#3726): macht aus s (dem Bild dieser Karte) den Streifen, der shift Pixel neben dem Sichtfeld liegt:
    // BG1 und BG2 um shift verschoben, ihre Tilemaps für diesen Ausschnitt aus den Zellen der Karte neu (außerhalb der
    // Karte leer), BG3 aus; das OBJ bleibt, wie es ist (Figuren eines Streifens setzt render_wide). Zeichnet man den
    // Streifen, steht dort die Karte, die das Original nicht zeigt.
    void write_strip(const Field& field, PpuState& s, int shift) const;
    // Wie weit die Karte links und rechts vom Sichtfeld (linke Kante view_x, Zeilen ab view_y) zusammenhängt: bis zur
    // Kartenkante oder bis zu einer leeren Spalte. Karten wie 81 legen mehrere Innenräume nebeneinander, den Nachbarn
    // soll das Breitbild nicht zeigen.
    WideRoom room_around(int view_x, int view_y) const;

    // Einstieg aus einem WRAM-Abzug (nach Field::restore_from_wram): Bank $7F, Streaming-Stand und -Puffer, Zeichen
    // und CGRAM so, wie die PPU sie am Bildende zeigt (was noch in den Warteschlangen steht, kommt erst mit nmi()).
    // Die Tilemaps füllt fill() nicht neu.
    void restore_from_wram(const Field& field, evermore::span<const std::uint8_t> wram);

    std::vector<std::uint8_t> vram = std::vector<std::uint8_t>(0x10000);
    std::array<std::uint16_t, 256> cgram{};
    // Zuletzt geschriebene Zelle oben links je Ebene ($0F92/$0F8E, $0F9A/$0F96) und die WRAM-Puffer.
    std::array<int, 2> stream_col{}, stream_row{};
    std::array<std::array<std::uint16_t, 32>, 2> row_buffer{}, col_buffer{};  // $097A/$09BA, $08FA/$093A

private:
    bool blank_column(int cx, int row0) const;
    void load_graphic_slots();
    void sync_grid(const Field& field);
    std::uint16_t bank_word(std::uint32_t byte) const;
    std::uint16_t cell_word(int layer, std::uint32_t cell_byte) const;
    void put_tilemap(int layer, int index, std::uint16_t v, bool queued);
    void load_anim_graphic(const Field& field, std::size_t channel, int frame, bool queued);

    const Room& room_;
    std::vector<std::uint8_t> bank7f_;
    std::vector<std::pair<int, std::uint8_t>> vram_queue_;    // DMA-Warteschlange ($013F): VRAM-Byte, Wert
    std::vector<std::pair<int, std::uint16_t>> word_queue_;   // Objektstempel ($1176/$11F6): VRAM-Wort, Wert
    std::vector<std::pair<int, std::uint16_t>> cgram_queue_;  // CGRAM-Warteschlange ($1294): Farbe, Wert
    int stamp_budget_ = 10;                                   // $1170, im NMI auf 10
    std::vector<std::uint8_t> shown_frame_;                   // Animationsbild je Kanal, das zuletzt in VRAM ging
    std::array<std::uint16_t, 256> synced_colors_{};
    re::optional<HudAssets> hud_assets_;
    re::optional<std::array<std::uint16_t, 4>> latched_scroll_;  // BG1 hofs, vofs, BG2 hofs, vofs
};

}  // namespace evermore

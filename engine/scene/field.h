#pragma once
// Kartenszene (Feld): baut den BG-Teil des Bildzustands so, wie der Kartenlader des Spiels ($908F68) und die
// Feldroutinen ihn halten. Quelle ist die eigene Extraktion (world/room), kein ROM-Code läuft. Nachgebaut nach
// dem Code des Spiels (Adressen im Kommentar, Europa-ROM), geprüft gegen das Slice-Orakel und Mesen-Aufnahmen
// Bild für Bild (tests/test_field.cpp).
//
// VRAM: BG-Zeichen ab Byte $4000 (Grafikslots aus Block 1, dann die Animationskanäle), Tilemap BG1 ab Byte $0000,
// BG2 ab $0800, je 32x32 Einträge zu 16x16 Pixeln. Die Tilemaps füllt das Spiel beim Setzen der Kamera ganz
// ($9094D2: löschen, dann 17 Spalten x 15 Zeilen ab der Kamera) und streamt danach je Bild höchstens eine Zeile und
// eine Spalte nach ($9098FF), über Puffer im WRAM, die immer die ganze Zeile bzw. Spalte schreiben (der Teil
// außerhalb der 17 bzw. 15 neuen Einträge ist der alte Pufferinhalt).
// CGRAM: Zeilen 1 bis 7 aus den Palettenfamilien; Farbzyklen drehen Abschnitte davon ($90D582).
// Register: Mode 1, BG1/BG2 16x16, TM/TS/CGADSUB/CGWSEL aus dem Raumkopf, Scrollwerte aus der Kamera nach der
// Scrollart des Raums (Kopfbyte 8, $7E241F).
// HUD: Kasten der Lebenspunkte auf BG3 (draw_hud).
// Noch nicht nachgebaut: Objekte aus Abschnitt 3 (Türen, die Skripte stempeln), Kameragrenzen, die
// Scrollarten 1, 4 und 5.
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "gfx/ppu.h"
#include "world/room.h"

namespace evermore {

// HUD auf BG3: Kasten mit Lebenspunkten je Figur. Grafik und Farben lädt $CF86E6 (Zeichen $3E9-$3FE nach VRAM
// $3E90 aus $C4:3D44, CGRAM 8-15 aus $C4:3EA4), den Kasten (10x3 Einträge, Vorlage $CF8000) zeichnet $CF9133.
// Zeichen $3FE überschreibt danach ein anderer Teil des Spiels (in allen Prüfpunkten $00 oder $FF), er fehlt hier.
struct HudAssets {
    std::vector<std::uint8_t> chars;        // Zeichen $3E9-$3FD, 0x150 Byte, 2 bpp
    std::array<std::uint16_t, 8> colors{};  // CGRAM 8-15 (BG3-Paletten 2 und 3)
    std::array<std::uint16_t, 30> box{};    // Zeile für Zeile
};
HudAssets read_hud_assets(std::span<const std::uint8_t> rom);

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

class FieldScene {
public:
    // carry: Stand der vorigen Szene (carry()), beim ersten Laden leer.
    explicit FieldScene(const Room& room, FieldCarry carry = {});
    FieldCarry carry() const { return {grid_, row_buffer, col_buffer}; }

    // Parameter der Parallax-Scrollarten (Scrollart 2 und 3, $909B7A/$909B93): Faktor in 1/256 auf das 16fache der
    // Kamera ($7E22FA/$7E22FB), Abzug von der Kamera ($7E2417/$7E2419), Grundwert ($0F3A), Zuschlag ($7E241B/D).
    struct Parallax {
        int mul_x = 0x14, mul_y = 0x14, sub_x = 0, sub_y = 0, base = 0, add_x = 0, add_y = 0;
    };
    Parallax parallax;

    // Kamera oben links in Kartenpixeln ($7E0059/$7E005B). set_camera_full füllt die Tilemaps neu (Kamerasprung),
    // set_camera streamt wie ein Spielbild (eine Zeile und eine Spalte je Ebene).
    void set_camera_full(int x, int y);
    void set_camera(int x, int y);
    // Die beiden Tilemap-Schritte einzeln, nach den Scrollwerten in hofs/vofs (für Szenen, die selbst scrollen).
    void fill_tilemaps();
    void stream_tilemaps();
    int camera_x() const { return cam_x_; }
    int camera_y() const { return cam_y_; }

    // Ein Takt der Feldroutinen: Kachelanimation ($90A1B9) und Farbzyklen ($90D582). Das Spiel ruft beide nicht in
    // jedem Bild (Vorspann-Texte, Ladebilder), deshalb einzeln aufrufbar.
    void tick_animation();
    void tick_palettes();
    void tick() {
        tick_palettes();
        tick_animation();
    }

    // Wie im Spiel landen die VRAM- und CGRAM-Schreibzugriffe von Streaming, Kachelanimation und Farbzyklen in einer
    // Warteschlange, die erst der nächste NMI überträgt: am Ende eines Spielbilds zeigt die PPU noch den Stand vor
    // den Takten dieses Bildes. nmi() überträgt die Warteschlange (zu Beginn jedes Spielbilds aufrufen).
    void nmi();

    // HUD-Kasten einer Figur an Spalte col, Zeile row der BG3-Tilemap ($051D/$051F je Figur) mit Lebenspunkten
    // hp von max_hp ($CF9150: hp rechtsbündig vor dem "/", max_hp linksbündig dahinter, Ziffern ohne führende Nullen
    // wie $80870C). Geprüft sind zweistellige Werte (Prüfpunkte 70 bis 73: 30/30). Die Mittelzeile zeigt $2BFF wie in
    // den Prüfpunkten; den Balken darunter zeichnen Sprites.
    void draw_hud(const HudAssets& hud, int col, int row, int hp, int max_hp);

    // Schreibt VRAM ($0000-$0FFF Tilemaps, $4000-$BFFF Zeichen), CGRAM-Zeilen 1 bis 7 und die BG-Register; mit HUD
    // dazu dessen Zeichen, CGRAM 8-15, die Kasten-Einträge der BG3-Tilemap ($1000) und BG3 auf dem Hauptschirm.
    // Den Rest von BG3 (Textfenster) schreibt die Textanzeige.
    void write(PpuState& s) const;

    // Einstieg mitten im Spiel aus einem WRAM-Abzug (128 KB, $7E0000 bei 0): Kamera, Parallaxe, Animations- und
    // Zyklusstand, Streaming-Stand und -Puffer. Danach zeigen Zeichen und CGRAM den Stand dieses Moments
    // (Animationsbild je Kanal geladen, Zyklen angewandt), Bank $7F samt den Zellen, die Skripte umgestellt haben;
    // die Tilemaps füllt set_camera_full nicht neu.
    void restore_from_wram(const std::vector<std::uint8_t>& wram);

    // Zustand wie im WRAM des Spiels, für Tests und zum Einstieg aus einem Abzug.
    struct AnimState {
        std::int8_t timer = 0;      // $5018,X
        std::uint8_t frame = 0;     // $4FE6,X
        std::uint8_t count = 0xFF;  // $504A,X (0xFF = endlos, 0 = steht)
    };
    std::vector<AnimState> anim;
    struct CycleSlot {
        std::uint8_t first = 0, a = 0, b = 0, counter = 0;  // $1374, $1394, $13B4, $13F4
        std::int8_t speed = 0;                              // $13D4 (0 = frei)
    };
    std::array<CycleSlot, 32> cycles{};
    std::array<std::uint16_t, 256> cgram{};     // CGRAM, wie das Spiel sie zuletzt geschrieben hat
    std::array<std::uint16_t, 256> palette{};   // Palettenpuffer $7E6187 (Quelle der Zyklen)
    std::vector<std::uint8_t> vram = std::vector<std::uint8_t>(0x10000);
    // Streaming: zuletzt geschriebene Zelle oben links je Ebene ($0F92/$0F8E, $0F9A/$0F96) und die WRAM-Puffer.
    int stream_col[2] = {}, stream_row[2] = {};
    std::array<std::array<std::uint16_t, 32>, 2> row_buffer{}, col_buffer{};  // $097A/$09BA, $08FA/$093A
    std::uint16_t hofs[2] = {}, vofs[2] = {};

private:
    void scroll_registers();
    std::uint16_t grid_word(std::uint32_t byte) const;  // Wort aus dem Bild von $7F0000
    std::uint16_t cell_word(int layer, std::uint32_t cell) const;
    void put_tilemap(int layer, int index, std::uint16_t v, bool queued);
    void load_anim_graphic(int channel, int frame, bool queued);
    void cycle_to_cgram(const CycleSlot& s, int a, int b, bool queued);

    const Room& room_;
    std::vector<std::pair<int, std::uint8_t>> vram_queue_;   // VRAM-Byteadresse, Wert
    std::vector<std::pair<int, std::uint16_t>> cgram_queue_;  // Farbnummer, Wert
    std::vector<std::uint8_t> grid_;  // Bank $7F (64 KB), siehe load_bank7f
    std::optional<HudAssets> hud_;
    std::vector<std::pair<int, std::uint16_t>> hud_cells_;  // Index in der BG3-Tilemap, Eintrag
    int cam_x_ = 0, cam_y_ = 0;
    int columns_ = 17;  // $0FAE
};

}  // namespace evermore

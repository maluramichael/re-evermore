#pragma once
// Kartenszene (Feld), Zustand mit Bedeutung: Kamera und Lage der Ebenen, Raster (welcher Stempel in welcher Zelle),
// Kachelanimation, Farbzyklen, Objekte aus Abschnitt 3 und der HUD-Kasten. Nachgebaut nach dem Code des Spiels
// (Adressen im Kommentar, Europa-ROM), geprüft gegen das Slice-Orakel und Mesen-Aufnahmen Bild für Bild
// (tests/test_field.cpp). Hier steht nichts über VRAM, Tilemaps oder Register: daraus macht scene/field_snes das
// Bild im SNES-Format (docs/plan.md, "Path to an engine of its own").
//
// Noch nicht nachgebaut: die Scrollarten 1, 4 und 5 (weder der Vorspann noch Karte 70 nutzen sie) und die
// Kameragrenzen (die Kamera kommt bis zur Figurensteuerung von außen).
#include <array>
#include <cstdint>
#include <functional>
#include <vector>
#include "core/span.h"

#include "world/room.h"

namespace evermore {

class Field {
public:
    explicit Field(const Room& room);
    const Room& room() const { return room_; }

    // Parameter der Parallax-Scrollarten 2 und 3 ($909B7A/$909B93): Faktor in 1/256 auf das 16fache der Kamera
    // ($7E22FA/$7E22FB), Abzug von der Kamera ($7E2417/$7E2419), Grundwert ($0F3A), Zuschlag ($7E241B/D).
    struct Parallax {
        int mul_x = 0x14, mul_y = 0x14, sub_x = 0, sub_y = 0, base = 0, add_x = 0, add_y = 0;
    };
    Parallax parallax;

    // Kamera oben links in Kartenpixeln ($7E0059/$7E005B); setzt die Lage der Ebenen nach der Scrollart des
    // Raums (Kopfbyte 8, $7E241F).
    void set_camera(int x, int y);
    int camera_x() const { return cam_x_; }
    int camera_y() const { return cam_y_; }
    // Lage jeder Ebene (0 = BG1 vorn, 1 = BG2 Boden) oben links in Kartenpixeln, 16 Bit wie im Spiel.
    std::array<std::uint16_t, 2> layer_x{}, layer_y{};

    // Raster: je Zelle der Byteversatz ihres Stempelsatzes (Werte wie in der Zeigertabelle $7F0000).
    std::vector<std::uint16_t> cells;
    // Kachelwort einer Ebene in Zelle cell (innerhalb der Karte).
    std::uint16_t tile(int layer, int cell) const;
    int record_base() const { return room_.width * room_.height * 2; }

    // Kachelanimation ($90A1B9) und Farbzyklen ($90D582). Das Spiel ruft beide nicht in jedem Bild (Vorspann-
    // Texte, Ladebilder), deshalb einzeln.
    struct AnimState {
        std::int8_t timer = 0;      // $5018,X
        std::uint8_t frame = 0;     // $4FE6,X
        std::uint8_t count = 0xFF;  // $504A,X (0xFF = endlos, 0 = steht)
    };
    std::vector<AnimState> anim;
    // Gibt die Zahl der Bildwechsel zurück, höchstens kAnimChangesPerTick ($90A1BF); so viele Uploads teilen sich das
    // NMI mit den Figuren ($90A288).
    static constexpr int kAnimChangesPerTick = 10;
    int tick_animation();
    // Script command $62 ($90A2A7) for the channels of a group. start: $FF goes on from the picture that stands there,
    // 0 and 1 begin with the first one, n with picture n - 1. end: below the number of pictures it stops at that
    // picture, $FF never stops, from $0100 on its low byte is the number of changes.
    void set_tile_animation(int group, std::uint16_t start, std::uint16_t end);

    struct CycleSlot {
        std::uint8_t first = 0, a = 0, b = 0, counter = 0;  // $1374, $1394, $13B4, $13F4
        std::int8_t speed = 0;                              // $13D4 (0 = frei)
    };
    std::array<CycleSlot, 32> cycles{};
    std::array<std::uint16_t, 256> palette{};  // Palettenpuffer $7E6187 (Quelle der Zyklen)
    std::array<std::uint16_t, 256> colors{};   // sichtbare Farben nach den Zyklen
    void tick_palettes();
    // $90D043: the background palettes from family skipped of the map on, at most seven. With no family left everything
    // stays. The original sends the sprite rows of a map with more than seven families again too, nothing changes
    // there.
    void load_families(std::size_t skipped);

    // Objekte aus Abschnitt 3: Zustand, Ziel und Zeitzähler je Objekt ($10D0, $1080, $1120; 0xFF = ruht).
    struct ObjectState {
        std::uint8_t state = 0, target = 0, timer = 0xFF;
    };
    std::vector<ObjectState> objects;
    // Skriptbefehl $5C ($90A372): Ziel setzen. immediate (Bit 15 oder schwarzer Schirm) stellt sofort um, sonst
    // läuft die Umstellung Schritt für Schritt über tick_objects und run_stamp.
    void set_object(int index, int target, bool immediate);
    void tick_objects();  // $90A421, einmal je Feldbild
    // Stempel in Arbeit ($90A4AB): wendet die XOR-Werte des laufenden Schritts Zelle für Zelle an. may_continue()
    // wird vor jeder Zelle gefragt (false: hier anhalten, im nächsten Bild weiter), changed(cell, alt, neu) nach jeder
    // geänderten Zelle. Das Anhalten gibt es im Original nur wegen des Tilemap-Budgets des NMI; eine Ausgabe ohne
    // SNES-Grenzen lässt may_continue immer true.
    void run_stamp(const std::function<bool()>& may_continue,
                   const std::function<void(int, std::uint16_t, std::uint16_t)>& changed);
    bool stamping() const { return stamp_object_ >= 0; }

    // HUD-Kasten einer Figur ($CF9133): an/aus, Spalte und Zeile der BG3-Fläche ($051D/$051F), Lebenspunkte.
    struct Hud {
        bool on = false;
        int col = 0, row = 0, hp = 0, max_hp = 0;
    };
    Hud hud;

    // Einstieg mitten im Spiel aus einem WRAM-Abzug (128 KB, $7E0000 bei 0): Kamera, Parallaxe, Raster aus $7F,
    // Animations-, Zyklus- und Objektstand. Die Farben gelten danach für den Stand nach dem letzten Takt.
    void restore_from_wram(evermore::span<const std::uint8_t> wram);
    // Danach: Palettenpuffer und Farben aus dem WRAM statt aus dem Raum (Skripte der Karte färben um, ein Abzug nach
    // ihnen zeigt das). Der Einstieg im Spielablauf nimmt die Farben des Raums: dort steht der Puffer oft vor der
    // CGRAM.
    void restore_palette_from_wram(evermore::span<const std::uint8_t> wram);

private:
    void layer_positions();
    void start_stamp(int object, int step);
    const Room& room_;
    int cam_x_ = 0, cam_y_ = 0;
    int objects_active_ = 0;  // $0FB2: Zahl der Objekte mit laufendem Zähler beim letzten Takt
    int stamp_object_ = -1, stamp_step_ = 0;
    std::size_t stamp_cell_ = 0;
};

// The color cycles in the memory of the game, one byte per place and field.
inline constexpr std::size_t kCycleFirst = 0x1374, kCycleA = 0x1394, kCycleB = 0x13B4, kCycleSpeed = 0x13D4,
                             kCycleCounter = 0x13F4;
// Farbzyklus anmelden ($90D532; b0: Zeile in Bits 4-6, erste Farbe darin in Bits 0-3) und alle einen Takt weiter
// ($90D582), auch für den Flug (scene/flight).
void register_cycle(std::array<Field::CycleSlot, 32>& slots, std::uint8_t b0, std::int8_t speed, std::uint8_t length);
// The same at a given place ($90D536): cycle has the first color, the speed and the length in b.
void register_cycle_at(std::array<Field::CycleSlot, 32>& slots, int place, Field::CycleSlot cycle);
void tick_cycles(std::array<Field::CycleSlot, 32>& slots, const std::array<std::uint16_t, 256>& palette,
                 std::array<std::uint16_t, 256>& colors);

// Ein Schritt eines Farbzyklus vor bzw. zurück ($90D5B9) und die Farbfolge eines Platzes ($90D5EB): CGRAM[first..]
// = Puffer[first + b..] (a Farben), dahinter Puffer[first..] (b Farben).
void cycle_step(std::int8_t speed, std::uint8_t& a, std::uint8_t& b);
void cycle_unstep(std::int8_t speed, std::uint8_t& a, std::uint8_t& b);
void apply_cycle(const Field::CycleSlot& s, std::uint8_t a, std::uint8_t b,
                 const std::array<std::uint16_t, 256>& palette, std::array<std::uint16_t, 256>& colors);

}  // namespace evermore

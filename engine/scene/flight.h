#pragma once
// Flug der Fluchtkapsel ($80BC00 mit Art 4, Europa-ROM): eine eigene Schleife des Spiels mit eigener Karte in Mode 7,
// je Videobild ein Durchlauf ($80C284). Hier steht der Zustand mit Bedeutung: Weg über die Karte, Kurs, Höhe,
// Helligkeit, Drehung und Maßstab der Karte, die Farbzyklen und die beiden Bilder des Jets. Die SNES-Form (VRAM, OAM,
// Register) baut scene/flight_snes daraus. Geprüft gegen die Prüfpunkte 102 bis 104 (tests/test_flight.cpp).
//
// Die Routine kennt weitere Arten ($0E72: das gesteuerte Flugzeug und andere Zwischenflüge), die kommen im
// nachgebauten Teil des Spiels nicht vor und sind nicht gebaut.
#include <array>
#include <cstdint>
#include <vector>
#include "re/optional.h"

#include "core/bytes.h"
#include "scene/field.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"

namespace evermore {

// Was die Extraktion aus der ROM holt: Rechentabellen, Karte und Grafik des Flugs.
struct FlightData {
    std::array<std::int16_t, 320> sine{};      // $80:88A3, 256 je Vollkreis, Kosinus ab +64 ($80:8923)
    std::array<std::uint16_t, 128> zoom{};     // $80:F7C4: Maßstab der Karte je Höhe
    std::array<std::uint8_t, 128> divisor{};   // $80:F904: Teiler des Schaukelns je Höhe
    std::vector<std::uint8_t> tiles, tilemap;  // Mode 7, je 16 KiB ($C6:37DA)
    // Farben nach allen Ladungen von $80BE30: Grundpalette, $C5:248E, $C5:224E und die zwei OBJ-Paletten des Jets.
    std::array<std::uint16_t, 256> colors{};
    // Feste Grafik ($C6:0000 nach VRAM-Wort $4000, $C5:228E nach $6000, $C6:6BBB nach $6800, $C6:6FBB nach $6C00).
    std::vector<std::uint8_t> ground_chars, obj_chars_6000, obj_chars_6800, obj_chars_6c00;
    std::array<std::uint8_t, 44> radar{};  // $80:E1D4: elf OAM-Einträge der Radaranzeige
};

// Wirft an der Extraktionsgrenze bei kaputten Daten.
FlightData read_flight_data(Bytes rom);

// Argumente des Skriptbefehls $99 ($0E76-$0E7B): Anfang und Ende in Feldern zu 16 Pixeln, Kurs am Anfang.
struct FlightPath {
    std::uint8_t from_x = 0, from_y = 0, to_x = 0, to_y = 0;
    std::uint16_t heading = 0;
};

// Parameter der zwei Tonbefehle eines Durchlaufs ($28 Musiklautstärke, $2C).
struct FlightSounds {
    std::uint16_t volume = 0, tone = 0;
};

// Lage der Karte unter dem Jet: Drehung mit Maßstab (a = cos, b = sin, 8.8), Drehpunkt und Ausschnitt in Pixeln.
struct FlightView {
    std::int16_t a = 0, b = 0;
    std::uint16_t center_x = 0, center_y = 0, scroll_x = 0, scroll_y = 0;
};

class Flight {
public:
    static constexpr int kJetParts = 2;
    // data muss länger leben, rom ebenso (Animationsskripte). nmi_count ($0100) beim Aufbau bestimmt eine Farbe.
    Flight(const FlightData& data, Bytes rom, const FlightPath& path, std::uint16_t nmi_count);

    // Ein Durchlauf; leer, wenn der Weg zu Ende ist (dann ändert sich nichts mehr).
    re::optional<FlightSounds> step(std::uint16_t nmi_count);

    const FlightView& view() const { return view_; }
    std::uint8_t brightness() const { return brightness_; }
    const std::array<std::uint16_t, 256>& colors() const { return colors_; }
    // Metasprite eines Teils des Jets (24-Bit-Zeiger, 0 = keins).
    std::uint32_t jet(int part) const { return jet_[static_cast<std::size_t>(part)].body(); }
    // Lage über der Karte, Höhe (0 bis 127) und zurückgelegter Teil des Wegs (0 bis 256).
    std::uint16_t x() const { return x_; }
    std::uint16_t y() const { return y_; }
    int height() const { return height_; }
    int progress() const { return progress_; }
    std::uint16_t heading() const { return heading_; }

private:
    void place();
    void fade(int parabola);
    void turn_map();
    void sway_map(std::uint8_t direction);
    void tick_jet();

    const FlightData* data_;
    SpriteRom rom_;
    FlightPath path_;
    int progress_ = 0;             // $0E74 - $100
    std::uint16_t x_ = 0, y_ = 0;  // $14AE, $14B0
    std::uint16_t heading_;        // $14B2
    int height_ = 0x7F;            // $14BC ($80BCD7)
    // Drehung ($BD) und Maßstab ($14C0), die der nächste Durchlauf für die Karte nimmt.
    std::uint8_t angle_ = 0;
    std::uint16_t zoom_ = 0;
    std::uint8_t brightness_ = 0;  // $0106
    FlightView view_;
    std::array<Field::CycleSlot, 32> cycles_{};
    std::array<std::uint16_t, 256> palette_{}, colors_{};
    std::array<ActorBlock, kJetParts> jet_{};
};

}  // namespace evermore

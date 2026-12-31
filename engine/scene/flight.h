#pragma once
// Escape pod flight ($80BC00 with type 4, European ROM): A separate game loop with its own Mode 7 map, one
// pass per video frame ($80C284). This is the logical state: Route over the map, heading, altitude, brightness,
// map rotation and scale, color cycles and the two jet pictures. scene/flight_snes builds the SNES form
// (VRAM, OAM, registers). Checked against checkpoints 102 through 104 (tests/test_flight.cpp).
//
// The routine supports other types ($0E72: the player-controlled aircraft and other interlude flights).
// For unimplemented types see scene/script_map_flight.cpp.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/bytes.h"
#include "scene/field.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"

namespace evermore {

// ROM extraction supplies the calculation tables, map and graphics for flight.
struct FlightData {
    std::array<std::int16_t, 320> sine{};      // $80:88A3, 256 per full turn, cosine from +64 ($80:8923)
    std::array<std::uint16_t, 128> zoom{};     // $80:F7C4: Map scale by altitude
    std::array<std::uint8_t, 128> divisor{};   // $80:F904: Rocking divisor by altitude
    std::vector<std::uint8_t> tiles, tilemap;  // Mode 7, 16 KiB each ($C6:37DA)
    // Colors after all loads by $80BE30: Base palette, $C5:248E, $C5:224E and the two jet OBJ palettes.
    std::array<std::uint16_t, 256> colors{};
    // Fixed graphics ($C6:0000 to VRAM word $4000, $C5:228E to $6000, $C6:6BBB to $6800, $C6:6FBB to $6C00).
    std::vector<std::uint8_t> ground_chars, obj_chars_6000, obj_chars_6800, obj_chars_6c00;
    std::array<std::uint8_t, 44> radar{};  // $80:E1D4: Eleven OAM entries for the radar
};

// Throws at the extraction boundary on malformed data.
FlightData read_flight_data(Bytes rom);

// Arguments to script command $99 ($0E76-$0E7B): Start and end in 16-pixel cells, and initial heading.
struct FlightPath {
    std::uint8_t from_x = 0, from_y = 0, to_x = 0, to_y = 0;
    std::uint16_t heading = 0;
};

// Arguments to the two sound commands per pass ($28 music volume, $2C).
struct FlightSounds {
    std::uint16_t volume = 0, tone = 0;
};

// Map position under the jet: Scaled rotation (a = cos, b = sin, 8.8), pivot and viewport in pixels.
struct FlightView {
    std::int16_t a = 0, b = 0;
    std::uint16_t center_x = 0, center_y = 0, scroll_x = 0, scroll_y = 0;
};

class Flight {
public:
    static constexpr int kJetParts = 2;
    // data and rom (animation scripts) must outlive the flight.
    Flight(const FlightData& data, Bytes rom, const FlightPath& path);

    // One pass. Empty when the route ends and the state stops changing.
    std::optional<FlightSounds> step(std::uint16_t nmi_count);

    const FlightView& view() const { return view_; }
    std::uint8_t brightness() const { return brightness_; }
    const std::array<std::uint16_t, 256>& colors() const { return colors_; }
    // Metasprite for one part of the jet (24-bit pointer, 0 = none).
    std::uint32_t jet(int part) const { return jet_[static_cast<std::size_t>(part)].body(); }
    // Position over the map, altitude (0 to 127) and route progress (0 to 256).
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
    // Rotation ($BD) and scale ($14C0) the next pass uses for the map.
    std::uint8_t angle_ = 0;
    std::uint16_t zoom_ = 0;
    std::uint8_t brightness_ = 0;  // $0106
    FlightView view_;
    std::array<Field::CycleSlot, 32> cycles_{};
    std::array<std::uint16_t, 256> palette_{}, colors_{};
    std::array<ActorBlock, kJetParts> jet_{};
};

}  // namespace evermore

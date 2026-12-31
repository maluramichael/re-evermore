#pragma once
// Map scene (field), logical state: camera and layer positions, grid (the stamp in each cell), tile animation,
// color cycles, section 3 objects and HUD box. Based on the game's code (addresses in comments, European ROM),
// checked frame by frame against the slice oracle and Mesen recordings (tests/test_field.cpp). scene/field_snes
// turns this state into an SNES frame, including VRAM, tilemaps and registers (docs/plan.md, "Path to an engine of its
// own").
//
// Still missing: scroll modes 1, 4 and 5 (neither the intro nor map 70 uses them) and camera bounds (the camera
// is supplied externally up to the point where player control starts).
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

    // Parameters for parallax scroll modes 2 and 3 ($909B7A/$909B93): factor in units of 1/256 applied to 16 times the
    // camera ($7E22FA/$7E22FB), camera subtraction ($7E2417/$7E2419), base ($0F3A), addition ($7E241B/D).
    struct Parallax {
        int mul_x = 0x14, mul_y = 0x14, sub_x = 0, sub_y = 0, base = 0, add_x = 0, add_y = 0;
    };
    Parallax parallax;

    // Top-left camera position in map pixels ($7E0059/$7E005B). Positions layers according to the room's scroll mode
    // (header byte 8, $7E241F).
    void set_camera(int x, int y);
    int camera_x() const { return cam_x_; }
    int camera_y() const { return cam_y_; }
    // Top-left position of each layer (0 = BG1 foreground, 1 = BG2 ground) in map pixels, 16 bits as in the game.
    std::array<std::uint16_t, 2> layer_x{}, layer_y{};

    // Grid: each cell stores the byte offset of its stamp record, as in the pointer table at $7F0000.
    std::vector<std::uint16_t> cells;
    // Tile word for a layer at cell (within the map).
    std::uint16_t tile(int layer, int cell) const;
    int record_base() const { return room_.width * room_.height * 2; }

    // Tile animation ($90A1B9) and color cycles ($90D582) can run separately because the game skips them on some
    // frames (intro text and loading screens).
    struct AnimState {
        std::int8_t timer = 0;      // $5018,X
        std::uint8_t frame = 0;     // $4FE6,X
        std::uint8_t count = 0xFF;  // $504A,X (0xFF = endless, 0 = stopped)
    };
    std::vector<AnimState> anim;
    // Returns the number of frame changes, capped at kAnimChangesPerTick ($90A1BF). These uploads share the NMI
    // with figure uploads ($90A288).
    static constexpr int kAnimChangesPerTick = 10;
    int tick_animation();
    // Script command $62 ($90A2A7) for the channels of a group. start: $FF goes on from the picture that stands there,
    // 0 and 1 begin with the first one, n with picture n - 1. end: below the number of pictures it stops at that
    // picture, $FF never stops, from $0100 on its low byte is the number of changes.
    void set_tile_animation(int group, std::uint16_t start, std::uint16_t end);

    struct CycleSlot {
        std::uint8_t first = 0, a = 0, b = 0, counter = 0;  // $1374, $1394, $13B4, $13F4
        std::int8_t speed = 0;                              // $13D4 (0 = free)
    };
    std::array<CycleSlot, 32> cycles{};
    std::array<std::uint16_t, 256> palette{};  // Palette buffer $7E6187 (source for color cycles)
    std::array<std::uint16_t, 256> colors{};   // Visible colors after cycling
    void tick_palettes();
    // $90D043: the background palettes from family skipped of the map on, at most seven. With no family left everything
    // stays. The original sends the sprite rows of a map with more than seven families again too, nothing changes
    // there.
    void load_families(std::size_t skipped);

    // Section 3 objects: state, target and timer per object ($10D0, $1080, $1120; 0xFF = idle).
    struct ObjectState {
        std::uint8_t state = 0, target = 0, timer = 0xFF;
    };
    std::vector<ObjectState> objects;
    // Script command $5C ($90A372): Set the target. immediate (bit 15 or a black screen) changes it at once.
    // Otherwise tick_objects and run_stamp apply the change step by step.
    void set_object(int index, int target, bool immediate);
    void tick_objects();  // $90A421, once per field frame
    // Stamp in progress ($90A4AB): Apply the current step's XOR values cell by cell. Call may_continue() before
    // each cell (false pauses until the next frame), then changed(cell, alt, neu) after each changed cell. The original
    // pauses because of the NMI tilemap budget. A renderer without SNES limits can have may_continue always return
    // true.
    void run_stamp(const std::function<bool()>& may_continue,
                   const std::function<void(int, std::uint16_t, std::uint16_t)>& changed);
    bool stamping() const { return stamp_object_ >= 0; }

    // A figure's HUD box ($CF9133): visibility, column and row of the BG3 area ($051D/$051F), hit points.
    struct Hud {
        bool on = false;
        int col = 0, row = 0, hp = 0, max_hp = 0;
    };
    Hud hud;

    // Resume mid-game from a WRAM dump (128 KB, $7E0000 at 0): camera, parallax, grid from $7F, and animation, cycle
    // and object state. The colors then represent the state after the last tick.
    void restore_from_wram(evermore::span<const std::uint8_t> wram);
    // Then load the palette buffer and colors from WRAM. Map scripts recolor them, which a later dump reflects.
    // Entering through normal gameplay uses the room colors because the buffer there is often ahead of CGRAM.
    void restore_palette_from_wram(evermore::span<const std::uint8_t> wram);

private:
    void layer_positions();
    void start_stamp(int object, int step);
    const Room& room_;
    int cam_x_ = 0, cam_y_ = 0;
    int objects_active_ = 0;  // $0FB2: Number of objects with active timers on the last tick
    int stamp_object_ = -1, stamp_step_ = 0;
    std::size_t stamp_cell_ = 0;
};

// The color cycles in the memory of the game, one byte per place and field.
inline constexpr std::size_t kCycleFirst = 0x1374, kCycleA = 0x1394, kCycleB = 0x13B4, kCycleSpeed = 0x13D4,
                             kCycleCounter = 0x13F4;
// Register a color cycle ($90D532; b0: row in bits 4-6, first color in that row in bits 0-3) and advance all cycles
// one tick ($90D582). Also used for flight (scene/flight).
void register_cycle(std::array<Field::CycleSlot, 32>& slots, std::uint8_t b0, std::int8_t speed, std::uint8_t length);
// The same at a given place ($90D536): cycle has the first color, the speed and the length in b.
void register_cycle_at(std::array<Field::CycleSlot, 32>& slots, int place, Field::CycleSlot cycle);
void tick_cycles(std::array<Field::CycleSlot, 32>& slots, const std::array<std::uint16_t, 256>& palette,
                 std::array<std::uint16_t, 256>& colors);

// One step forward or backward through a color cycle ($90D5B9) and the slot's color order ($90D5EB): CGRAM[first..]
// = buffer[first + b..] (a colors), followed by buffer[first..] (b colors).
void cycle_step(std::int8_t speed, std::uint8_t& a, std::uint8_t& b);
void cycle_unstep(std::int8_t speed, std::uint8_t& a, std::uint8_t& b);
void apply_cycle(const Field::CycleSlot& s, std::uint8_t a, std::uint8_t b,
                 const std::array<std::uint16_t, 256>& palette, std::array<std::uint16_t, 256>& colors);

}  // namespace evermore

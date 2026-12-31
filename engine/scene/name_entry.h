#pragma once
// Name entry (slice 1, step S4, docs/plan.md): "Enter Character Name" with a character grid, cursor, delete,
// and finish, as shown by the game after START on the title screen with an empty save or after "New Game" in the load
// menu (boy). The game names the dog later through an event script (script command at $8CE5A2, buffer $7E:2234, after
// the intro): Who::Dog only sets the default name and has not been checked against the oracle.
//
// Derived from game code (secret-of-evermore-re docs/text.md, "Name entry and load menu screens" section):
//   $808C02  title without a save: $808CAD (font 0, window system $8CAED7, menu screen $8CBB0A), $8D8000
//            (frame, four windows, text, character grid), fade in ($0B83 = $800F), $8D824F (input)
//   $8CBBE4  input loop: cursor sprites ($9080CE, metasprites $CD:335A and $CD:3353), buttons with
//            repeat $808838, left/right/up/down in the 18x4 wrapping grid, B sets the character under the
//            cursor (0x7F deletes, 0x7E finishes), Y deletes, START finishes.
//   $8D824F  empty name on finish: mosaic blink ($8CBF53), then continue entering.
//
// This file holds the meaningful state (name, cursor, name window, blinking, brightness); the picture in the
// scene/name_entry_snes.h builds the SNES-format image from it.
//
// Frame numbers match the oracle and tests/test_title.cpp: F = ppu.frameCount at frame start. step(buttons) receives
// state is what the controller reports when queried during the current frame; the game evaluates it on the next frame.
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

// One part of a metasprite (secret-of-evermore-re docs/sprites.md "Metasprite format").
struct SpriteChunk {
    std::uint8_t flags = 0;  // bit 0: 16x16 block, otherwise 8x8
    int x = 0, y = 0;
    std::uint16_t block = 0;
};

// $8CBF53: mosaic blink frames (empty name, empty slot in the load menu).
constexpr int kMenuFlashSteps = 10;

constexpr int kNameGridCols = 18;
constexpr int kNameGridCells = 72;

constexpr std::uint32_t kNameTitleText = 0xC52065;  // "Enter Character Name"
constexpr std::uint32_t kNameHelpText = 0xC5207A;

struct NameEntryData {
    Font font;                                           // font 0
    std::vector<std::uint8_t> chars;                     // Zeichenraster $8C:B9B9, genau kNameGridCells Codes
    std::vector<std::uint8_t> title_text;                // $C5:2065 "Enter Character Name"
    std::vector<std::uint8_t> help_text;                 // $C5:207A
    std::vector<std::uint8_t> default_boy;               // $C5:0711 (leer)
    std::vector<std::uint8_t> default_dog;               // $C5:0712 (leer, Skriptaufruf); "The Dog" steht bei $C5:0713
    WindowPattern win_pattern{};                         // background tile for windows, $C4:1F64
    WindowBaseData window_base;                          // window pattern 0 and text colors (scene/snes_frame.h)
    std::vector<std::uint8_t> border_tiles;              // $C4:2534, 0x80 Byte -> VRAM-Wort $1F80 (Kacheln $3F0-$3F7)
    std::vector<std::uint8_t> bg1_chr;                   // $C4:25B4, 0x1000 Byte -> VRAM-Wort $2000 (8bpp)
    std::vector<std::uint8_t> bg1_map;                   // $C4:3634, 0x700 Byte -> VRAM-Wort $0000
    std::vector<std::uint8_t> pal_menu_text;             // $C4:2524, colors 0-3 in the load menu and load prompt
    std::vector<std::uint8_t> pal_border;                // $C4:252C, colors 8-11
    std::vector<std::uint8_t> pal_bg1;                   // $C4:35B4, colors 32-95
    std::vector<std::uint8_t> pal_obj;                   // $90:A8D2, colors 0xB1-0xBF (OBJ palette 3, $90CFDB)
    std::vector<SpriteChunk> grid_cursor;                // Metasprite $CD:335A
    std::vector<SpriteChunk> name_cursor;                // Metasprite $CD:3353
    std::vector<std::vector<std::uint8_t>> grid_blocks;  // graphics for the four 8x8 blocks (32 bytes each)
    std::vector<std::uint8_t> name_block;                // graphics for the 16x16 block (128 bytes)
};

// Read data from the headerless European ROM. Throws if the ROM is too short or corrupt (extraction boundary).
NameEntryData extract_name_entry(Bytes rom);

// Empty window with the game's window structure: size in tiles, first text line, line spacing; 4 spaces,
// spacing 1, margin 0 (shared with the load menu).
TextWindow menu_window(int width, int height, int top, int line_gap);

class NameEntryState {
public:
    enum class Who : std::uint8_t { Boy, Dog };
    // Source: from title ($808C02: base $808CAD, $8D8000, music, sprites, and fade in for kSpritesAfter frames
    // after setup) or from the load menu with "New Game" ($8DCBB3: only $8CB3B2 and $8D8000, the base and
    // the menu text palette remain, no music, kSpritesAfterMenu). From the field (NAME_INPUT $7F, $8CE57B):
    // menu screen $8CBB0A and $8D8000 on the map, timed as from the load menu.
    enum class From : std::uint8_t { Title, LoadMenu, Field };

    // Timing measured against the oracle (Mesen, European ROM, PAL).
    static constexpr int kSpritesAfter = 100;
    static constexpr int kSpritesAfterMenu = 13;
    // Name window $7E:0379: 13x2 tiles, first text line 2.
    static constexpr int kNameWinWidth = 13, kNameWinHeight = 2, kNameWinTop = 2;

    // name: existing name in the field (the previous name after Game Over), empty: ROM default.
    NameEntryState(const NameEntryData& data, int first_frame, Who who, From from,
                   const std::vector<std::uint8_t>& name = {});
    NameEntryState(NameEntryData&&, int, Who, From,
                   const std::vector<std::uint8_t>& = {}) = delete;  // holds a reference to the data

    // Advance one frame; buttons: queried during the current frame.
    void step(std::uint16_t buttons);

    int frame() const { return frame_; }
    int first_frame() const { return first_; }
    From from() const { return from_; }
    bool done() const { return done_; }
    // Entered name (character codes), as in buffer $7E:2210 or $7E:2234.
    const std::vector<std::uint8_t>& name() const { return name_; }
    const TextWindow& name_window() const { return name_win_; }
    // Counts every change to the name window image (glyphs; the renderer then reloads it). Deleting a space
    // only moves the write position and does not count.
    int name_revision() const { return name_revision_; }
    int cursor() const { return cursor_; }  // grid cell 0-71
    // Cursor sprites created (from fade-in onward), visible (not during blinking or after finishing), name cursor
    // on in this frame (blinks 16 frames on, 16 off).
    bool cursors_created() const { return cursors_created_; }
    bool cursors_visible() const { return cursors_created_ && flash_frame_ < 0 && finish_frame_ < 0; }
    bool name_cursor_on() const { return name_cursor_on_; }
    // Mosaic blink: step 1 through kMenuFlashSteps, 0 = off.
    int flash_step() const { return flash_step_; }
    // Brightness 0-15, blank: forced blanking.
    int brightness() const { return brightness_; }
    bool blank() const { return blank_; }
    // Sound triggered by the game in this frame ($8C8662), 0 if none: 0x03 cursor, 0x40 character,
    // 0x3F delete, 0x12 finish.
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
    int blink_ = 0;      // frame counter for the name cursor blink loop
    bool name_cursor_on_ = false;
    KeyRepeat repeat_{kPadDirections | Pad::B | Pad::Y | Pad::Start};  // $DF00
    bool cursors_created_ = false;
    int fade_in_ = 0;        // next brightness during fade-in, 0 = off
    int finish_frame_ = -1;  // frame where finish was processed
    int flash_frame_ = -1;   // frame where START with an empty name was processed
    int flash_step_ = 0;
    int brightness_ = 0;
    bool blank_ = true;
    bool done_ = false;
    int sound_ = 0;
    std::uint16_t pending_ = 0;  // buttons queried last frame, evaluated by the game now
};

}  // namespace evermore

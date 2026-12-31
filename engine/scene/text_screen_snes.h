#pragma once
// SNES output for text on BG3 (state in scene/text_screen): the tilemap mirror ($7F:C800) with window borders and
// HUD boxes, and how it maps to VRAM and text colors. When a script closes a window, the original uploads the
// affected rows in the next NMI ($8CB1AC, $808650, $8083DD). A scene that takes over the display writes it to the
// picture on its first NMI.
#include <array>
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "scene/text_screen.h"
#include "text/window.h"
#include "text/window_snes.h"

namespace evermore {

// VRAM bytes of the BG3 tilemap ($1000, 32x32 entries) and the limits of the mirrored portion: $8CB397 uploads rows
// 0-27 (through $1700). HUD glyphs from $3E90 are outside the text display.
constexpr std::size_t kBg3MapByte = 0x1000;
constexpr std::size_t kBg3MirrorBytes = 0x700;
constexpr std::size_t kBg3HudCharsByte = 0x3E90;
constexpr std::size_t kBg3MapBytes = 0x800;  // Full 32x32 tilemap, followed by window tiles
// Rows 0-23 in this image match the mirror at $7F:C800. Below them, HUD boxes exist only in VRAM.
constexpr std::size_t kBg3PlainBytes = 24 * 64;
constexpr std::uint16_t kBg3HoleEntry = 0x23FF;   // cleared cells, for the HUD boxes and the coin in a shop title
constexpr std::uint16_t kBg3BlankEntry = 0x0FFF;  // Blank window tile $3FF

// Placement of a window from its record in the WRAM image (+ $14, $16, $1A, $26, $28).
WindowPlacement window_placement(evermore::span<const std::uint8_t> memory, std::uint16_t record);

class TextScreenSnes {
public:
    // rom provides the window background tile ($C4:1F64) and text colors ($C4:24E4).
    explicit TextScreenSnes(Bytes rom);

    // Text display VRAM image (64 KiB, only $1000-$3E90 appears on screen). put_entry, fill, place, close and
    // reset_map write here what the game writes to the mirror and NMI transfer queue.
    std::vector<std::uint8_t> vram = std::vector<std::uint8_t>(0x10000);

    // One BG3 tilemap entry (row and column in the 32x32 ring).
    void put_entry(int row, int col, std::uint16_t entry);
    void fill(int row0, int rows, int col0, int cols, std::uint16_t entry);
    // $8CB097: the window's tilemap entries persist after closing until a window overwrites them.
    void place(const TextWindow& window, const WindowPlacement& p);
    // $8CB1AC (script windows, +$2A bit 0: no closing animation): fill the window and a one-tile border with $03FF.
    void close(const TextWindow& window, const WindowPlacement& p);
    // One step of closing a framed window ($8CB247-$8CB280): blank the bottom border row and draw the frame around
    // height rows ($8CB426).
    void roll_up(const TextWindow& window, const WindowPlacement& p, int height);
    // One step of opening ($8CB097-$8CB1A4): draw the first `rows` rows and the frame around them, using the
    // full-height tile numbers.
    void roll_down(const TextWindow& window, const WindowPlacement& p, int rows);
    // Decorative window border (ring menu title window, +$2A without bit 0).
    void frame(const TextWindow& window, const WindowPlacement& p);
    // Continuation marker for framed windows ($8CB922 on, $8CB96B off): two cells before the right edge in the row
    // below the text.
    void more_mark(const TextWindow& window, const WindowPlacement& p, bool shown);
    // After loading a map, the entire mirror holds the blank tile (checkpoint 27 dump). VRAM rows 28-31 again match
    // name entry (before: its VRAM, checkpoint 42 and 43 dumps). The loader leaves window tiles from $1800 alone
    // (oracle: identical across transitions 26/27, 34/35 and 42/43).
    void reset_map(evermore::span<const std::uint8_t> before);
    // Rebuild windows after a menu screen ($8CAED7): leftover menu VRAM, blank tile throughout the mirror, and no
    // open window whose tiles need uploading.
    void reset_after_menu(evermore::span<const std::uint8_t> menu_vram);
    // The part of the mirror read by map output during streaming (FieldSnes::set_window_mirror).
    evermore::span<const std::uint8_t> mirror_rows() const {
        return evermore::span<const std::uint8_t>(vram).subspan(kBg3MapByte, kBg3PlainBytes);
    }

    // Text display into the picture: text colors 1-3, the tilemap part of the VRAM and the tiles of the windows.
    // memory: WRAM image with the window records.
    void write(PpuState& s, const TextScreen& text, evermore::span<const std::uint8_t> memory);

private:
    void upload(const ScriptWindow& window, evermore::span<const std::uint8_t> memory);

    Bytes rom_;                                   // Window background tiles ($C4:1F64 through $C4:1FE4)
    std::array<std::uint16_t, 4> text_colors_{};  // Window CGRAM 0-3 ($C4:24E4)
    bool built_ = false;  // The main window has appeared in the tilemap, so its tiles belong in VRAM
};

}  // namespace evermore

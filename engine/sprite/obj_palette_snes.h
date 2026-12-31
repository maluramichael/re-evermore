#pragma once
// OBJ palettes (CGRAM rows 8 to 15) track which ROM palette is in each row.
// The SNES output writes colors 1 to 15 from $90:ptr+2 as the game does ($90CF5D). Color 0 stays as it was.
// During forced blank, DMA writes immediately to CGRAM. Otherwise the palette goes to the CGRAM queue ($7E1294),
// which the NMI drains while $0F3E is clear ($808393). Other effects (flashes and blends) write to those
// same rows through cgram.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "gfx/ppu.h"
#include "sprite/sprite_rom.h"
#include "world/room.h"

namespace evermore {

class ObjPaletteSnes {
public:
    static constexpr int kFirstColor = 128;  // first OBJ color in CGRAM
    static constexpr int kRowColors = 16;
    // The palette in row (0 to 7) starts at color 1. Color 0 stays as it was ($90CFFE).
    static constexpr int row_first_color(int row) { return kFirstColor + kRowColors * row + 1; }

    explicit ObjPaletteSnes(evermore::span<const std::uint8_t> rom) : rom_(rom) {}

    // Palette ptr (bank $90) in OBJ row (0 to 7). forced_blank is bit 7 of $0106 at the call.
    void load(int row, std::uint16_t ptr, bool forced_blank);
    // Other colors for the same queue (blends and palettes from other game state), starting at color first (128 to
    // 255), in game order.
    void queue(int first, evermore::span<const std::uint16_t> colors);
    void nmi();

    // Map loader during forced blank: $90CBCD clears CGRAM 16-255, then $90D043 (from $90908D) uses
    // DMA ($8085FA) to load 16 colors per map palette family from the palette buffer, starting at color 16.
    // From the eighth family onward this reaches the OBJ rows, where the buffer still holds previous writes.
    // This many colors starting at 128 reach CGRAM before the actors load their own palettes:
    static constexpr std::size_t map_load_colors(std::size_t families) {
        if (families <= kRoomBgFamilies) return 0;
        return std::min<std::size_t>((families - kRoomBgFamilies) * kRowColors, 256 - kFirstColor);
    }
    // buffer: those colors from the palette buffer ($7E6287 = color 128).
    void map_load(evermore::span<const std::uint16_t> buffer);

    std::array<std::uint16_t, 8> loaded{};   // last palette pointer loaded per row
    std::array<std::uint16_t, 128> cgram{};  // CGRAM colors 128 to 255 as seen by the PPU

    void write(PpuState& s) const;
    int rom_misses() const { return rom_.misses(); }
    int dropped_uploads() const { return dropped_; }  // full queue or out-of-range first. Should stay at 0.

private:
    struct Upload {
        int first;  // CGRAM color
        std::vector<std::uint16_t> colors;
    };
    SpriteRom rom_;
    std::vector<Upload> queue_;
    int dropped_ = 0;
};

}  // namespace evermore

#pragma once
// Slot menu (Esc) and loading display during replay, drawn like the overlay into the finished picture after the
// renderer, never into the PpuState. Double size font (8x12 pixels per character) on a darkened picture:
//   on top title or last message, left the nine slots, right the preview picture of the chosen one (half size),
//   below it its details, at the bottom the keys.
// What the lines say is built by game/dev_slots.h; here is only drawing (debug lies below game).
#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "debug/debug_keys.h"
#include "gfx/image.h"

namespace evermore::debug {

constexpr int kMenuScale = 2;
// Characters per line across the full width of a SNES picture (256 pixels, 4 pixels border per side).
constexpr int kMenuLineChars = 31;

struct SlotRow {
    std::string label;  // "3 FIELD"
    bool used = false;
    bool loadable = true;  // false: belongs to another start (gray)
};

struct SlotMenuView {
    std::array<SlotRow, kDevSlots> rows;
    int selected = 1;
    std::vector<std::string> details;  // for the chosen slot
    const Image* preview = nullptr;    // chosen slot, half picture size; nullptr: none
    std::string message;               // instead of the title, if set
};

// Key lines at the bottom of the menu (at most kMenuLineChars characters each).
std::vector<std::string> slot_menu_help();

void draw_slot_menu(Image& img, const SlotMenuView& view);

// Loading display: picture darkened, title with percent ("LOADING SLOT 3 45%"), bar, below it "ESC CANCEL".
void draw_progress(Image& img, std::string_view title, int percent);

}  // namespace evermore::debug

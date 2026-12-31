#pragma once
// SNES output for name entry: turns NameEntryState (scene/name_entry.h) into the PpuState frame by frame, as the game
// sets VRAM, OAM, CGRAM, and registers. Details used only for byte equality (register leftovers from
// multiplication, order of NMI writes, sprite slots from the allocator) are here.
#include <cstdint>
#include <vector>

#include "gfx/ppu.h"
#include "scene/name_entry.h"
#include "scene/ppu_writer.h"
#include "scene/snes_frame.h"

namespace evermore {

// $8CBB0A: menu screen (registers, BG1 background, frame tiles, palettes); also used by ring menu status pages.
void menu_screen_setup(const NameEntryData& d, PpuState& ppu, PpuRegWriter& w);
// Base for menu screens ($808CAD), shared with the load menu: window system $8CAED7 (tiles $3FE/$3FF,
// text colors, window pattern) and menu screen $8CBB0A.
void menu_base_setup(const NameEntryData& d, PpuState& ppu, PpuRegWriter& w);
// $8CBB0A: BG1 through BG3 unscrolled (vofs $FFFF because of the first row).
void menu_scroll(NmiShadows& sh);

class NameEntrySnes {
public:
    NameEntrySnes(const NameEntryData& data, const PpuState& start);
    NameEntrySnes(NameEntryData&&, const PpuState&) = delete;  // holds a reference to the data
    // After NameEntryState::step: the resulting frame.
    void render(const NameEntryState& st);
    const PpuState& ppu() const { return ppu_; }

private:
    void setup(const NameEntryState& st);
    void load_cursor_graphics();
    void compose_cursors(const NameEntryState& st);
    void emit(const std::vector<SpriteChunk>& ms, int x, int y, int& slot_index);

    const NameEntryData& d_;
    PpuState ppu_;
    PpuRegWriter writer_;
    NmiShadows sh_;
    bool cursor_graphics_ = false;
    int uploaded_revision_ = -1;
};

// Scene = state + SNES output, for tests and playback against the oracle.
class NameEntryScene {
public:
    using Who = NameEntryState::Who;
    using From = NameEntryState::From;
    static constexpr int kSpritesAfter = NameEntryState::kSpritesAfter;
    static constexpr int kSpritesAfterMenu = NameEntryState::kSpritesAfterMenu;

    // first_frame: frame where the game sets up name entry (after title frame 2173). start: frame state at the
    // beginning of that frame (end of the previous scene).
    NameEntryScene(const NameEntryData& data, const PpuState& start, int first_frame, Who who = Who::Boy,
                   From from = From::Title, const std::vector<std::uint8_t>& name = {})
        : state_(data, first_frame, who, from, name), snes_(data, start) {}
    NameEntryScene(NameEntryData&&, const PpuState&, int, Who = Who::Boy, From = From::Title,
                   const std::vector<std::uint8_t>& = {}) = delete;

    int frame() const { return state_.frame(); }
    const PpuState& state() const { return snes_.ppu(); }
    const NameEntryState& logic() const { return state_; }
    void step(std::uint16_t buttons) {
        state_.step(buttons);
        snes_.render(state_);
    }
    bool done() const { return state_.done(); }
    const std::vector<std::uint8_t>& name() const { return state_.name(); }
    int cursor() const { return state_.cursor(); }
    int sound() const { return state_.sound(); }

private:
    NameEntryState state_;
    NameEntrySnes snes_;
};

}  // namespace evermore

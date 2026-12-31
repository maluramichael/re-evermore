#pragma once
// SNES output for load confirmation: Windows and frames as in other menus, with portraits, icons and cursor
// through the figure engine (engine/sprite: SpriteSnes for OAM and sprite slots, ObjPaletteSnes for OBJ palettes).
#include <cstdint>
#include "core/span.h"

#include "gfx/ppu.h"
#include "scene/load_confirm.h"
#include "scene/name_entry.h"
#include "scene/ppu_writer.h"
#include "scene/snes_frame.h"
#include "sprite/obj_palette_snes.h"
#include "sprite/sprite_snes.h"

namespace evermore {

class LoadConfirmSnes {
public:
    LoadConfirmSnes(const NameEntryData& base, const LoadConfirmData& data, evermore::span<const std::uint8_t> rom,
                    const PpuState& start);
    // Keeps references to the data.
    LoadConfirmSnes(NameEntryData&&, const LoadConfirmData&, evermore::span<const std::uint8_t>,
                    const PpuState&) = delete;
    LoadConfirmSnes(const NameEntryData&, LoadConfirmData&&, evermore::span<const std::uint8_t>,
                    const PpuState&) = delete;

    // Sprite slot tables as the game has tracked them to this point (WRAM dump, 128 KB). Without these, the
    // engine starts empty (full_init), so the same pictures occupy different VRAM slots.
    void restore_sprites(evermore::span<const std::uint8_t> wram) { sprites_.restore_from_wram(wram); }
    void render(const LoadConfirmState& st);
    const PpuState& ppu() const { return ppu_; }

private:
    void setup(const LoadConfirmState& st);
    void draw_sprites(const LoadConfirmState& st);

    const NameEntryData& base_;
    const LoadConfirmData& d_;
    PpuState ppu_;
    PpuRegWriter writer_;
    NmiShadows sh_;
    SpriteSnes sprites_;
    ObjPaletteSnes palettes_;
};

// Scene = state + SNES output.
class LoadConfirmScene {
public:
    using Choice = LoadConfirmState::Choice;

    LoadConfirmScene(const NameEntryData& base, const LoadConfirmData& data, evermore::span<const std::uint8_t> rom,
                     const Sram& sram, int slot, const PpuState& start, int first_frame)
        : state_(base, data, sram, slot, first_frame), snes_(base, data, rom, start) {}
    LoadConfirmScene(NameEntryData&&, const LoadConfirmData&, evermore::span<const std::uint8_t>, const Sram&, int,
                     const PpuState&, int) = delete;
    LoadConfirmScene(const NameEntryData&, LoadConfirmData&&, evermore::span<const std::uint8_t>, const Sram&, int,
                     const PpuState&, int) = delete;

    void restore_sprites(evermore::span<const std::uint8_t> wram) { snes_.restore_sprites(wram); }
    int frame() const { return state_.frame(); }
    const PpuState& state() const { return snes_.ppu(); }
    const LoadConfirmState& logic() const { return state_; }
    void step(std::uint16_t buttons) {
        state_.step(buttons);
        snes_.render(state_);
    }
    Choice choice() const { return state_.choice(); }
    bool done() const { return state_.done(); }

private:
    LoadConfirmState state_;
    LoadConfirmSnes snes_;
};

}  // namespace evermore

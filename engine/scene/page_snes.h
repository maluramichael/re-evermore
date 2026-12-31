#pragma once
// SNES output for status pages (state: scene/page, scene/field_page): the menu screen in BG mode 4 over what the
// PPU inherited from the map. Frames and windows go to the tilemap mirror and BG2, text tiles to the address
// window structure specifies. What the page leaves in VRAM stays on return unless the map reloads it
// (MapSnes::return_from_menu).
#include <array>
#include <cstdint>
#include "core/span.h"

#include "core/bytes.h"
#include "gfx/ppu.h"
#include "scene/name_entry.h"
#include "scene/page.h"
#include "scene/ppu_writer.h"
#include "scene/snes_frame.h"

namespace evermore {

// $8CAFDD: decorative frame for style $0B17: graphics from VRAM words $0B80 and $1F40, CGRAM colors 4 through 7.
void load_frame_style(Bytes rom, std::uint16_t style, evermore::span<std::uint8_t> vram,
                      std::array<std::uint16_t, 256>& cgram);

class PageSnes {
public:
    // menu and rom must outlive this object.
    PageSnes(const NameEntryData& menu, Bytes rom) : menu_(&menu), rom_(rom) {}
    const NameEntryData& menu() const { return *menu_; }

    // $8CB2EA, $8CBB0A on the frame currently shown by the PPU.
    void enter(const PpuState& shown);
    // Frames, windows, and preview; wram: selected preview pattern and frame style.
    void show(const PageScreen& screen, Bytes wram);
    // Image without characters (map rendering adds them).
    void compose(std::uint8_t inidisp, PpuState& out) const;
    const PpuState& ppu() const { return ppu_; }

private:
    void show_preview(const PageFrame& box, Bytes wram);

    const NameEntryData* menu_;
    Bytes rom_;
    PpuState ppu_;
    PpuRegWriter writer_;
    TilemapMirror mirror_;
};

}  // namespace evermore

#include "scene/page_snes.h"

#include <algorithm>

#include "scene/name_entry_snes.h"
#include "script/memory.h"
#include "text/window_snes.h"

namespace evermore {
namespace {

constexpr std::uint32_t kStyleChars = 0x8CB025, kStyleColors = 0x8CB03B, kStyleBank = 0xC40000;
constexpr std::uint16_t kLastStyle = 0x14;
constexpr std::size_t kStyleBytes = 0xA0, kStyleExtra = 0x60, kStyleExtraBytes = 0x10, kFrameColor = 4;
constexpr std::size_t kPreviewTile = 0x1F78 * 2;  // preview pattern
constexpr std::uint16_t kPreviewEntry = 0x23EF;   // Kachel $3EF
constexpr std::uint16_t kMapVofs = 0x3FF;         // Schatten $FFFF: erste Zeile
constexpr std::size_t kPatternBytes = 16;

// VRAM word address for tiles by window structure ($8CAED7).
int vram_word(PageSlot slot) {
    switch (slot) {
        case PageSlot::Title:
            return 0x0C00;
        case PageSlot::Second:
            return 0x0E80;
        case PageSlot::Third:
            return 0x1100;
        case PageSlot::Fourth:
            return 0x1380;
        case PageSlot::Fifth:
            return 0x1600;
        case PageSlot::Sixth:
            return 0x1880;
        case PageSlot::Heading:
            return 0x1D80;
    }
    return 0x0C00;
}

evermore::span<const std::uint8_t> rom_part(Bytes rom, std::uint32_t snes, std::size_t count) {
    const std::size_t at = hirom_to_file(snes);
    if (at + count > rom.size()) return {};
    return rom.subspan(at, count);
}

}  // namespace

void load_frame_style(Bytes rom, std::uint16_t style, evermore::span<std::uint8_t> vram,
                      std::array<std::uint16_t, 256>& cgram) {
    const std::uint16_t s = std::min(style, kLastStyle);
    const std::uint32_t chars = kStyleBank + peek_u16(rom, hirom_to_file(kStyleChars + s));
    const std::uint32_t colors = kStyleBank + peek_u16(rom, hirom_to_file(kStyleColors + s));
    put_palette(cgram, static_cast<int>(kFrameColor), rom_part(rom, colors, 8));
    put_vram(vram, kVramPatternTiles, rom_part(rom, chars, kStyleBytes));
    put_vram(vram, kVramPatternTiles2, rom_part(rom, chars + kStyleExtra, kStyleExtraBytes));
}

void PageSnes::enter(const PpuState& shown) {
    ppu_ = shown;
    mirror_.fill();
    mirror_.upload(ppu_.vram);
    menu_screen_setup(*menu_, ppu_, writer_);
    for (std::size_t i = 0; i < 3; ++i) {
        ppu_.regs.hofs[i] = 0;
        ppu_.regs.vofs[i] = kMapVofs;
    }
}

void PageSnes::show(const PageScreen& screen, Bytes wram) {
    mirror_.fill();
    for (const PageFrame& f : screen.frames)
        text_border(mirror_.map(), f.col, f.row, f.cols, f.rows, kTextMapWord, f.selected);
    for (const PageWindow& w : screen.windows) {
        const WindowPlacement at{w.row, w.col, w.vram != 0 ? w.vram : vram_word(w.slot), 0};
        text_window_tilemap(w.text, at, mirror_.map());
        text_window_upload(w.text, menu_->win_pattern, at, ppu_.vram);
    }
    if (screen.preview) show_preview(*screen.preview, wram);
    if (screen.menu_colors) put_palette(ppu_.cgram, 0, menu_->pal_menu_text);
    mirror_.upload(ppu_.vram);
}

// $8D9A71: pattern at tile $3EF, box filled with it, decorative frame of the selected style around it.
void PageSnes::show_preview(const PageFrame& box, Bytes wram) {
    const std::uint16_t pattern = peek_u16(wram, script::kWindowPatternOption);
    put_vram(ppu_.vram, kPreviewTile, rom_part(rom_, kStyleBank + pattern, kPatternBytes));
    load_frame_style(rom_, peek_u16(wram, script::kWindowStyleOption), ppu_.vram, ppu_.cgram);
    constexpr auto kMapByte = static_cast<std::size_t>(kTextMapWord) * 2;
    for (int row = box.row; row < box.row + box.rows; ++row)
        for (int col = box.col; col < box.col + box.cols; ++col)
            write_u16(mirror_.map(), kMapByte + static_cast<std::size_t>(row * 32 + col) * 2, kPreviewEntry);
    TextWindow area;
    area.width = box.cols;
    area.height = box.rows;
    text_window_frame(area, {box.row, box.col, 0, 0}, mirror_.map());
}

void PageSnes::compose(std::uint8_t inidisp, PpuState& out) const {
    out = ppu_;
    out.regs.inidisp = inidisp;
}

}  // namespace evermore

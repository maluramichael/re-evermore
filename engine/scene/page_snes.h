#pragma once
// SNES-Ausgabe der Statusseiten (Zustand: scene/page, scene/field_page): das Menübild in BG-Modus 4 auf dem, was die
// PPU von der Karte hat. Rahmen und Fenster gehen in den Tilemap-Spiegel und nach BG2, die Textkacheln an die Adresse
// ihrer Fensterstruktur. Was die Seite im VRAM hinterlässt, bleibt auf dem Rückweg stehen, soweit die Karte es nicht
// neu lädt (MapSnes::return_from_menu).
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

// $8CAFDD: Zierrahmen des Stils $0B17: Zeichen ab VRAM-Wort $0B80 und $1F40, CGRAM-Farben 4 bis 7.
void load_frame_style(Bytes rom, std::uint16_t style, evermore::span<std::uint8_t> vram,
                      std::array<std::uint16_t, 256>& cgram);

class PageSnes {
public:
    // menu und rom müssen länger leben.
    PageSnes(const NameEntryData& menu, Bytes rom) : menu_(&menu), rom_(rom) {}
    const NameEntryData& menu() const { return *menu_; }

    // $8CB2EA, $8CBB0A auf dem Bild, das die PPU zeigt.
    void enter(const PpuState& shown);
    // Rahmen, Fenster und Vorschau; wram: eingestelltes Muster und Rahmenstil der Vorschau.
    void show(const PageScreen& screen, Bytes wram);
    // Bild ohne Figuren (die schreibt die Kartenausgabe dazu).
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

#pragma once
// OBJ-Paletten (CGRAM-Zeilen 8 bis 15): Zustand mit Bedeutung ist, welche Palette der ROM in welcher Zeile liegt;
// die SNES-Ausgabe schreibt sie wie das Spiel ($90CF5D): Farben 1 bis 15 aus $90:ptr+2, Farbe 0 nie. Im
// erzwungenen Austasten geht die Palette sofort per DMA ins CGRAM, sonst in die CGRAM-Warteschlange ($7E1294),
// die der NMI leert, solange $0F3E frei ist ($808393). Andere Teile des Spiels (Blitze, Überblendungen) schreiben
// dieselben Zeilen über cgram.
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "gfx/ppu.h"
#include "sprite/sprite_rom.h"

namespace evermore {

class ObjPaletteSnes {
public:
    explicit ObjPaletteSnes(std::span<const std::uint8_t> rom) : rom_(rom) {}

    // Palette ptr (Bank $90) in OBJ-Zeile row (0 bis 7); forced_blank: $0106 Bit 7 beim Aufruf.
    void load(int row, std::uint16_t ptr, bool forced_blank);
    // Andere Farben derselben Warteschlange (Farbblenden, Paletten aus anderem Spielzustand), ab Farbe first (128 bis
    // 255), in der Reihenfolge des Spiels.
    void queue(int first, std::span<const std::uint16_t> colors);
    void nmi();

    std::array<std::uint16_t, 8> loaded{};   // Zeiger je Zeile, zuletzt geladen
    std::array<std::uint16_t, 128> cgram{};  // CGRAM-Farben 128 bis 255, wie die PPU sie hat

    void write(PpuState& s) const;
    int rom_misses() const { return rom_.misses(); }
    int dropped_uploads() const { return dropped_; }  // Warteschlange voll oder first außerhalb; sollte 0 bleiben

private:
    struct Upload {
        int first;  // CGRAM-Farbe
        std::vector<std::uint16_t> colors;
    };
    SpriteRom rom_;
    std::vector<Upload> queue_;
    int dropped_ = 0;
};

}  // namespace evermore

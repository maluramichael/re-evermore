#pragma once
// Gemeinsames Grundgerüst der SNES-Ausgabe der Menüszenen (Titel, Namenseingabe, Lademenü):
// Schattenregister des NMI, Tilemap-Spiegel, Paletten laden, Mosaik-Blinken. Die Eingabe steht in scene/pad.h.
#include <array>
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "gfx/ppu.h"
#include "scene/ppu_writer.h"

namespace evermore {

// $8CBF53: Mosaik auf allen Ebenen, Größe 1 bis 5 und zurück, ein Schritt pro Bild.
constexpr std::array<std::uint8_t, 10> kMosaicFlash = {0x1F, 0x2F, 0x3F, 0x4F, 0x5F, 0x4F, 0x3F, 0x2F, 0x1F, 0x00};

// Schattenregister, die der NMI-Handler $808256-$80838B jedes Bild in die PPU schreibt.
struct NmiShadows {
    std::uint8_t inidisp = 0x8F;
    std::array<std::uint16_t, 4> hofs{}, vofs{};
    std::uint8_t w12sel = 0, w34sel = 0, wobjsel = 0;

    static NmiShadows from(const PpuRegs& r);
    // Reihenfolge wie im Handler (wegen der Schreibzwischenspeicher der Rollregister).
    void write(PpuRegs& r, PpuRegWriter& w) const;
};

// Tilemap-Spiegel $7F:C800 der Fenster-Ebene, hier an seiner VRAM-Byteadresse (Wort $0800), damit die Rahmen- und
// Tilemap-Zeichner (text/window_snes.h) ihn wie das VRAM adressieren.
class TilemapMirror {
public:
    TilemapMirror() : mem_(0x10000, 0) {}
    evermore::span<std::uint8_t> map() { return mem_; }
    // $8CB3B2: alle 1024 Einträge $0FFF.
    void fill();
    // $8CB397: 0x700 Byte (Tilemap-Zeilen 0-27) ins VRAM.
    void upload(evermore::span<std::uint8_t> vram) const;

private:
    std::vector<std::uint8_t> mem_;
};

// Grundlage des Fenstersystems ($8CAED7), die Titel und Menüs gleich laden: Fenstermuster 0 und die Textfarben.
struct WindowBaseData {
    std::vector<std::uint8_t> pattern_tiles;   // $C4:1FF4, 0xA0 Byte -> VRAM-Wort $0B80
    std::vector<std::uint8_t> pattern_tiles2;  // $C4:2054, 0x10 Byte -> VRAM-Wort $1F40
    std::vector<std::uint8_t> pal_text;        // $C4:24E4, Farben 0-3
    std::vector<std::uint8_t> pal_pattern;     // $C4:24C4, Farben 4-7 ($8C:B03B[0])
};
// Wirft an der Extraktionsgrenze, wenn die ROM zu kurz ist.
WindowBaseData read_window_base(evermore::span<const std::uint8_t> rom);
constexpr std::size_t kVramPatternTiles = 0x0B80 * 2, kVramPatternTiles2 = 0x1F40 * 2;  // Byteadressen

// $8CB3C5: das Füllwort des Tilemap-Spiegels kommt aus dem Mode-7-Multiplikator (value * 1 über $2134); die
// Register behalten die geschriebenen Bytes.
void fill_multiply(PpuRegs& r, PpuRegWriter& w, std::uint16_t value);
constexpr std::uint16_t kMirrorFill = 0x0FFF;  // leerer Eintrag des Spiegels ($8CB3B2)

// Farben (BGR555, zwei Byte je Farbe) ab Farbe first ins CGRAM.
void put_palette(std::array<std::uint16_t, 256>& cgram, int first, evermore::span<const std::uint8_t> colors);
// Bytes ab Byteadresse at ins VRAM (abgeschnitten am Ende).
void put_vram(evermore::span<std::uint8_t> vram, std::size_t at, evermore::span<const std::uint8_t> data);

}  // namespace evermore

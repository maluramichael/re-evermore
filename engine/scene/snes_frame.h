#pragma once
// Gemeinsames Grundgerüst der Menüszenen (Namenseingabe, Lademenü; der Titel folgt): Tasten und ihre Wiederholung
// (Zustand), dazu die SNES-Ausgabe, die alle diese Szenen gleich machen: Schattenregister des NMI, Tilemap-Spiegel,
// Paletten laden, Mosaik-Blinken.
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "gfx/ppu.h"
#include "scene/ppu_writer.h"

namespace evermore {

// Tasten wie $4218/$0104 sie liefern.
enum class Pad : std::uint16_t {
    B = 0x8000,
    Y = 0x4000,
    Select = 0x2000,
    Start = 0x1000,
    Up = 0x0800,
    Down = 0x0400,
    Left = 0x0200,
    Right = 0x0100,
    A = 0x0080,
    X = 0x0040,
    L = 0x0020,
    R = 0x0010,
};

constexpr std::uint16_t operator|(Pad a, Pad b) {
    return static_cast<std::uint16_t>(static_cast<std::uint16_t>(a) | static_cast<std::uint16_t>(b));
}
constexpr std::uint16_t operator|(std::uint16_t a, Pad b) {
    return static_cast<std::uint16_t>(a | static_cast<std::uint16_t>(b));
}
constexpr bool pressed(std::uint16_t buttons, Pad p) {
    return (buttons & static_cast<std::uint16_t>(p)) != 0;
}
constexpr std::uint16_t kPadDirections = Pad::Up | Pad::Down | Pad::Left | Pad::Right;

// $808838: eine neue Taste wirkt sofort, eine gehaltene nach 15 Bildern, danach alle 5. mask wie der Aufrufer sie
// anlegt (Namenseingabe $DF00, Lademenü $9F00).
class KeyRepeat {
public:
    explicit KeyRepeat(std::uint16_t mask) : mask_(mask) {}
    // Tasten, die in diesem Bild wirken.
    std::uint16_t update(std::uint16_t buttons);

private:
    std::uint16_t mask_;
    std::uint16_t held_prev_ = 0;  // $0345
    int count_ = 15;               // $0343
};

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
    std::span<std::uint8_t> map() { return mem_; }
    // $8CB3B2: alle 1024 Einträge $0FFF.
    void fill();
    // $8CB397: 0x700 Byte (Tilemap-Zeilen 0-27) ins VRAM.
    void upload(std::span<std::uint8_t> vram) const;

private:
    std::vector<std::uint8_t> mem_;
};

// Farben (BGR555, zwei Byte je Farbe) ab Farbe first ins CGRAM.
void put_palette(std::array<std::uint16_t, 256>& cgram, int first, std::span<const std::uint8_t> colors);
// Bytes ab Byteadresse at ins VRAM (abgeschnitten am Ende).
void put_vram(std::span<std::uint8_t> vram, std::size_t at, std::span<const std::uint8_t> data);

}  // namespace evermore

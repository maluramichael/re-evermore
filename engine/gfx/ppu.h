#pragma once
// Gemeinsamer Vertrag für Slice 1 (docs/plan.md): der Bildzustand im Format der SNES-Grafik.
//
// Jede Szene (Logos, Titel, Menüs, Karten, Vorspann) baut aus den extrahierten Daten einen PpuState, und der eigene
// Renderer macht daraus das Bild. Kein ROM-Code läuft dafür: die Szene füllt VRAM, CGRAM, OAM und Register selbst.
// Dadurch lässt sich jede Hälfte für sich gegen das Orakel prüfen:
//   - Szene:    PpuState gleich dem Mesen-Abzug am Prüfpunkt (VRAM, CGRAM, OAM, Register byte-genau).
//   - Renderer: render(PpuState aus dem Mesen-Abzug) gleich dem Mesen-Bild, pixelgenau.
// Die Register stehen roh, wie das Spiel sie schreibt (Adresse im Kommentar), damit der Vergleich eindeutig ist.
// Ausnahme sind die doppelt beschriebenen Register: hofs/vofs, m7a bis m7vofs und fixed_color enthalten die Werte
// nach den Schreib-Latches der PPU (wie scene/ppu_writer und das Orakel sie nachbilden). Der Renderer nutzt von
// hofs/vofs 10 Bit, von m7x, m7y, m7hofs, m7vofs die unteren 13 Bit (vorzeichenbehaftet), die Matrix ganz.
// Besitzer: Renderer (engine/gfx). Änderungen von anderen nur als Vorschlag an den Integrator.
#include <array>
#include <cstdint>
#include <vector>

namespace evermore {

// Bildfläche der SNES und virtuelle Fläche von Renderer und Fenster: 256 x 224, mit Overscan (SETINI Bit 2) 239 Zeilen.
constexpr int kSnesWidth = 256;
constexpr int kSnesHeight = 224;
constexpr int kSnesHeightOverscan = 239;

struct PpuRegs {
    std::uint8_t inidisp = 0x80;                  // $2100 Bit 7 Zwangsaustastung, Bit 0-3 Helligkeit
    std::uint8_t obsel = 0;                       // $2101
    std::uint8_t oamaddl = 0, oamaddh = 0;        // $2102, $2103: nur für die OBJ-Prioritätsdrehung ($2103 Bit 7)
    std::uint8_t bgmode = 0;                      // $2105
    std::uint8_t mosaic = 0;                      // $2106
    std::array<std::uint8_t, 4> bgsc{};           // $2107-$210A
    std::uint8_t bg12nba = 0, bg34nba = 0;        // $210B, $210C
    std::array<std::uint16_t, 4> hofs{}, vofs{};  // $210D-$2114, je 10 Bit (Mode 7: 13 Bit in m7hofs/m7vofs)
    std::uint8_t m7sel = 0;                       // $211A
    std::int16_t m7a = 0, m7b = 0, m7c = 0, m7d = 0, m7x = 0, m7y = 0;  // $211B-$2120
    std::int16_t m7hofs = 0, m7vofs = 0;
    std::uint8_t w12sel = 0, w34sel = 0, wobjsel = 0;  // $2123-$2125
    std::uint8_t wh0 = 0, wh1 = 0, wh2 = 0, wh3 = 0;   // $2126-$2129
    std::uint8_t wbglog = 0, wobjlog = 0;              // $212A, $212B
    std::uint8_t tm = 0, ts = 0, tmw = 0, tsw = 0;     // $212C-$212F
    std::uint8_t cgwsel = 0, cgadsub = 0;              // $2130, $2131
    std::uint16_t fixed_color = 0;                     // $2132 als BGR555
    std::uint8_t setini = 0;                           // $2133
};

struct PpuState {
    std::vector<std::uint8_t> vram = std::vector<std::uint8_t>(0x10000);  // 64 KB, Byteadressen
    std::array<std::uint16_t, 256> cgram{};                               // BGR555
    std::array<std::uint8_t, 544> oam{};                                  // 512 + 32 Byte
    PpuRegs regs;                                                         // Stand am Bildanfang
    // Zeilenweise Änderungen (HDMA): ab Zeile `line` gilt `regs`. Leer, wenn das Bild ohne HDMA auskommt.
    // `line` ist die Bildzeile ab 0 (Zeile 0 = Scanline 1, die erste sichtbare), aufsteigend sortiert. Die OBJ einer
    // Zeile wertet die PPU in der Zeile davor aus, sie sehen also die Register der Vorzeile (wie die Hardware).
    struct LineChange {
        int line;
        PpuRegs regs;
    };
    std::vector<LineChange> lines;
};

}  // namespace evermore

#pragma once
// Schreibzugriffe auf die PPU-Register $2100-$2133 so, wie die Hardware sie annimmt.
//
// Die Szenen bauen den Bildzustand, indem sie dieselben Registerschreibungen wie das Spiel in derselben Reihenfolge
// ausführen (z. B. die Kopie der Schattenregister im NMI-Handler $80823E). Damit stimmen auch die Register, die zweimal
// geschrieben werden, byte-genau: Scrollregister teilen sich ein Latch, die Mode-7-Register ($211B-$2120, $210D,
// $210E) ein zweites, und $2132 setzt die Fixfarbe kanalweise. Dieselben Regeln baut das Orakel-Skript
// secret-of-evermore-re/tools/mesen/title_dump.lua aus den CPU-Schreibzugriffen nach. Mode-7-Werte stehen wie im
// Slice-Orakel (docs/slice.md) als 16-Bit-Wort, wie geschrieben; die Hardware nutzt von m7x, m7y, m7hofs, m7vofs
// nur die unteren 13 Bit.
#include <cstdint>

#include "gfx/ppu.h"

namespace evermore {

class PpuRegWriter {
public:
    // Ein Byte an $2100-$2133. Datenports (VRAM, CGRAM, OAM) und unbekannte Adressen werden ignoriert.
    void write(PpuRegs& r, unsigned addr, std::uint8_t v);
    // Zwei Schreibzugriffe nacheinander, erst das niedrige Byte (Scroll- und Mode-7-Register).
    void write_pair(PpuRegs& r, unsigned addr, std::uint16_t v) {
        write(r, addr, static_cast<std::uint8_t>(v));
        write(r, addr, static_cast<std::uint8_t>(v >> 8));
    }

private:
    std::uint8_t bg_latch_ = 0;  // gemeinsames Latch der BG-Scrollregister
    std::uint8_t h_latch_ = 0;   // untere drei Bits des letzten HOFS-Werts
    std::uint8_t m7_latch_ = 0;  // Latch der Mode-7-Register
};

}  // namespace evermore

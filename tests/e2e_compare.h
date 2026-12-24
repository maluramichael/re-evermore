#pragma once
// Vergleich eines Prüfpunkts im Ablauftest (tests/test_e2e.cpp): Bild, Register, VRAM, CGRAM und OAM gegen die Abzüge,
// mit den benannten Abweichungen (kE2eAllowed, kE2eAllowedPixels in e2e_compare.cpp) und den Abzügen der Engine.
#include <cstddef>
#include <string>
#include "core/span.h"
#include "re/filesystem.h"

#include "e2e_trace.h"
#include "gfx/ppu.h"

namespace evermore {
namespace test {

// Abweichungen einer Folge: alle und die außerhalb der benannten Bereiche (" VRAM 12 Byte anders ab $1234 ...").
struct Diff {
    std::string text;
    bool counted = false;  // eine Abweichung außerhalb von kE2eAllowed
};

struct Result {
    int bad_pixels = -1;                   // alle abweichenden Pixel
    int counted_pixels = -1;               // davon außerhalb von kE2eAllowedPixels
    int x0 = 0, y0 = 0, x1 = -1, y1 = -1;  // Rechteck um die abweichenden Pixel
    int hud_bytes = -1;                    // abweichende Byte der HP- und Ladezeile (BG3, Zeilen 25 und 26)
    Diff memory;
};

// Bei Abweichung im Bild liegt das eigene als <out_dir>/<prüfpunkt>.png.
Result compare(const PpuState& got, const Checkpoint& c, const re::fs::path& out_dir);
// EVERMORE_E2E_DUMP=1: Speicher jedes erreichten Prüfpunkts ablegen (Untersuchung von Abweichungen).
bool dump_memory();
void write_bytes(const re::fs::path& path, evermore::span<const unsigned char> bytes);

}  // namespace test
}  // namespace evermore

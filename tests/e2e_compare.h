#pragma once
// Comparison of a checkpoint in the run test (tests/test_e2e.cpp): picture, registers, VRAM, CGRAM and OAM against
// the dumps, with the named deviations (kE2eAllowed, kE2eAllowedPixels in e2e_compare.cpp) and the engine's dumps.
#include <cstddef>
#include <filesystem>
#include <string>
#include "core/span.h"

#include "e2e_trace.h"
#include "gfx/ppu.h"

namespace evermore::test {

// Deviations of one sequence: all of them and those outside the named ranges (" VRAM 12 bytes differ from $1234 ...").
struct Diff {
    std::string text;
    bool counted = false;  // a deviation outside of kE2eAllowed
};

struct Result {
    int bad_pixels = -1;                   // all deviating pixels
    int counted_pixels = -1;               // of these outside of kE2eAllowedPixels
    int x0 = 0, y0 = 0, x1 = -1, y1 = -1;  // rectangle around the deviating pixels
    int hud_bytes = -1;                    // deviating bytes of the HP and charge row (BG3, rows 25 and 26)
    Diff memory;
};

// If the picture deviates, ours is written as <out_dir>/<checkpoint>.png.
Result compare(const PpuState& got, const Checkpoint& c, const std::filesystem::path& out_dir);
// EVERMORE_E2E_DUMP=1: store the memory of every checkpoint reached (to investigate deviations).
bool dump_memory();
void write_bytes(const std::filesystem::path& path, evermore::span<const std::byte> bytes);

}  // namespace evermore::test

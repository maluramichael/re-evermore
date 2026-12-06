#pragma once
// trace.csv des Slice-Orakels (docs/slice.md): je Bild die gehaltenen Tasten und der Zustand am Bildende, für den
// Ablauftest (tests/test_e2e.cpp).
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <vector>

#include "scene/pad.h"

namespace evermore::test {

// Mesen-Bits der Spalte held (slice_oracle.lua, BTN) auf Pad-Bits.
inline constexpr evermore::Pad kOracleButtons[] = {evermore::Pad::A,      evermore::Pad::B,     evermore::Pad::X,
                                                   evermore::Pad::Y,      evermore::Pad::L,     evermore::Pad::R,
                                                   evermore::Pad::Select, evermore::Pad::Start, evermore::Pad::Up,
                                                   evermore::Pad::Down,   evermore::Pad::Left,  evermore::Pad::Right};

// Aus trace.csv (eine Zeile je Bild, gut 27000): gehaltene Tasten und Zustand am Bildende.
struct Trace {
    // Zustand am Bildende (Spalten boy_x, boy_y, cam_x, cam_y), -1 ohne Zeile
    struct Row {
        int inidisp = -1, boy_x = -1, boy_y = -1, cam_x = -1, cam_y = -1;
    };
    std::map<int, std::uint16_t> held;  // Bild -> Pad-Bits, nur Bilder mit Tasten
    std::vector<Row> rows;              // je Bild
    const Row* row(int frame) const {
        return frame >= 0 && static_cast<std::size_t>(frame) < rows.size() &&
                       rows[static_cast<std::size_t>(frame)].inidisp >= 0
                   ? &rows[static_cast<std::size_t>(frame)]
                   : nullptr;
    }
};

// false, wenn die Datei fehlt oder eine Spalte.
bool read_trace(const std::filesystem::path& path, Trace& out);

}  // namespace evermore::test

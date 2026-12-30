#pragma once
// Dateien des Slice-Orakels (docs/slice.md) für den Ablauftest (tests/test_e2e.cpp): trace.csv mit den gehaltenen
// Tasten und dem Zustand je Bildende, und die Liste der Prüfpunkte.
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "scene/pad.h"
#include "script/vm.h"
#include "support.h"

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
        std::uint32_t pass = 0;  // $0B19, 0 without the column
        std::uint64_t rng = 0;   // Zufall: Wörter $0133, $0135, $0137, $0139, $0133 in den oberen 16 Bit; 0 ohne Spalte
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

// The passes of the main loop from the column pass; empty without it.
PassClock trace_clock(const Trace& trace);

// Setzt den Zufall der Szene auf den Wert einer Zeile (Spalte rng).
void set_trace_rng(script::Vm& vm, std::uint64_t rng);

struct Checkpoint {
    int number = 0;
    int frame = 0;
    std::filesystem::path dir;
    std::string name;  // ohne Nummer
};

// Alle Prüfpunkte unter root mit Bildnummer, nach Nummer sortiert.
std::vector<Checkpoint> list_checkpoints(const std::filesystem::path& root);
// Zähler $0B19 des Originals an einem Prüfpunkt (WRAM-Abzug), 0 ohne Abzug.
std::uint32_t checkpoint_tick(const Checkpoint& c);

}  // namespace evermore::test

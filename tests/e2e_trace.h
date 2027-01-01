#pragma once
// Files of the slice oracle (docs/slice.md) for the run test (tests/test_e2e.cpp): trace.csv with the held keys
// and the state per frame end, and the list of checkpoints.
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

// Mesen bits of column held (slice_oracle.lua, BTN) to pad bits.
inline constexpr evermore::Pad kOracleButtons[] = {evermore::Pad::A,      evermore::Pad::B,     evermore::Pad::X,
                                                   evermore::Pad::Y,      evermore::Pad::L,     evermore::Pad::R,
                                                   evermore::Pad::Select, evermore::Pad::Start, evermore::Pad::Up,
                                                   evermore::Pad::Down,   evermore::Pad::Left,  evermore::Pad::Right};

// From trace.csv (one line per frame, a good 27000): held keys and state at the end of the frame.
struct Trace {
    // State at the end of the frame (columns boy_x, boy_y, cam_x, cam_y), -1 without a line
    struct Row {
        int inidisp = -1, boy_x = -1, boy_y = -1, cam_x = -1, cam_y = -1;
        std::uint32_t pass = 0;  // $0B19, 0 without the column
        std::uint64_t rng = 0;  // random words $0133, $0135, $0137, $0139, $0133 in the upper 16 bits; 0 without column
    };
    std::map<int, std::uint16_t> held;  // frame -> pad bits, only frames with keys
    std::vector<Row> rows;              // per frame
    const Row* row(int frame) const {
        return frame >= 0 && static_cast<std::size_t>(frame) < rows.size() &&
                       rows[static_cast<std::size_t>(frame)].inidisp >= 0
                   ? &rows[static_cast<std::size_t>(frame)]
                   : nullptr;
    }
};

// false if the file or a column is missing.
bool read_trace(const std::filesystem::path& path, Trace& out);

// The passes of the main loop from the column pass; empty without it.
PassClock trace_clock(const Trace& trace);

// Sets the random value of the scene to the value of a line (column rng).
void set_trace_rng(script::Vm& vm, std::uint64_t rng);

struct Checkpoint {
    int number = 0;
    int frame = 0;
    std::filesystem::path dir;
    std::string name;  // without the number
};

// All checkpoints under root with frame number, sorted by number.
std::vector<Checkpoint> list_checkpoints(const std::filesystem::path& root);
// Counter $0B19 of the original at a checkpoint (WRAM dump), 0 without a dump.
std::uint32_t checkpoint_tick(const Checkpoint& c);

}  // namespace evermore::test

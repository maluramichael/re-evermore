#pragma once
// A Mesen run of the ring menu (secret-of-evermore-re tools/field/ring_probe.py): frames.bin (WRAM excerpts per
// frame), ring.txt (drawings, texts, sounds) and a full WRAM dump as the base for everything the
// excerpts do not hold.
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "menu/ring_geometry.h"

namespace evermore::test {

// One pass of the ring loop: what happened between two drawings of the HUD head ($8FC615). frame is the frame
// in which it began (a pass can run across the end of a frame).
struct RingPass {
    int frame = 0;
    std::map<int, menu::RingPoint> icons;  // entry -> screen
    std::optional<menu::RingPoint> cursor;
};

struct RingText {
    int frame = 0;
    std::string text;
};

class RingRun {
public:
    // false if a file is missing.
    bool load(const std::filesystem::path& dir);

    int first_frame() const { return frames_.empty() ? 0 : frames_.begin()->first; }
    int last_frame() const { return frames_.empty() ? 0 : frames_.rbegin()->first; }
    bool has_frame(int frame) const { return frames_.count(frame) != 0; }
    // Full work memory at the end of frame frame (base with the excerpts of the frame on top).
    const std::vector<std::uint8_t>& wram(int frame);
    std::uint16_t word(int frame, std::uint16_t address);

    const RingPass* pass(int frame) const;
    // Frames in which the ring loop does something: passes, leaving for a page, closing.
    bool steps(int frame) const { return steps_.count(frame) != 0; }
    bool opens(int frame) const { return opens_.count(frame) != 0; }  // $8EA0B3

    std::vector<std::pair<int, int>> sounds;  // (frame, sound) from the ring code (bank $8E)
    std::vector<RingText> texts;              // title lines of the ring
    int icon_draws = 0, cursor_draws = 0;

private:
    void read_log(const std::filesystem::path& path);
    void log_line(const std::string& line, RingPass& pending);

    std::map<int, std::vector<std::uint8_t>> frames_;
    std::map<int, RingPass> passes_;
    std::set<int> steps_, opens_;
    std::vector<std::uint8_t> wram_;
    int wram_frame_ = -1;
};

// Folder of the runs: EVERMORE_RING_RUNS, else <rom folder>/../ring, else assets/dumps/ring in the neighbor repo.
std::filesystem::path ring_runs_dir(const std::string& rom_dir);

}  // namespace evermore::test

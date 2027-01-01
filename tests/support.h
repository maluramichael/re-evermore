#pragma once
// Shared helpers of the test cases: load the ROM, read files, find the dump folders and report missing dumps as
// skipped (skip(), check.h).
//
// Code page: main gets rom_dir as char** in the ANSI code page of the system (evermore_test has no UTF-8 manifest),
// and GetFileAttributesA, fopen and the environment variables read the same way. So all paths here go through
// std::filesystem::path, which also converts narrow strings in the ANSI code page to UTF-16; never byte by
// byte (std::wstring(s.begin(), s.end()) breaks umlauts).
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <istream>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "scene/sound_command.h"

namespace evermore::test {

// Inputs and frame numbers, one rule for all tests: a scene step from frame F on (Scene::step, Flow::step,
// BootScene::step) processes the keys the game reads in the blanking after frame F; after that the
// scene shows frame F + 1.
// - Mesen runs of the scenes (title_dump.lua, text_name_dump.py, SOE_INPUT "F:key"): setInput at the poll in the
//   blanking after frame F, so step F.
// - Slice oracle (slice_oracle.lua): trace.csv names in row F the keys that were set at the end of frame F - 1 and
//   read right after, so step F - 1. Proven by the column pad ($0EC8, written by the NMI after it,
//   stored before the NMI of frame F): START stands there already in row 2153, and with step 2152 the title in the
//   run fades out frame by frame as in column inidisp (2157 to 2170, tests/test_e2e.cpp).
inline constexpr int kTraceInputLead = 1;
// START at the title, held two frames. The scene runs (name/, title/, save/) have it in step 2153 (the numbers
// from trace.csv fed in as SOE_INPUT), the slice oracle one frame earlier.
inline constexpr int kSceneRunStartStep = 2153;
inline constexpr int kSliceStartStep = 2153 - kTraceInputLead;
inline constexpr int kStartHeldSteps = 2;

// File name of the supported ROM in the ROM folder.
inline constexpr char kEuropeRomName[] = "Secret of Evermore (Europe).sfc";

// <rom_dir>/<name> as a path.
std::filesystem::path rom_file(const std::string& rom_dir, const std::string& name = kEuropeRomName);

// Headerless bytes of the Europe ROM (engine/rom load_rom); empty if it is missing or not the Europe version.
std::vector<std::uint8_t> load_europe_rom(const std::string& rom_dir);

// Whole file; false if it is missing or not fully readable.
bool read_file(const std::filesystem::path& path, std::vector<std::uint8_t>& out);

// Folder with local dumps: the environment variable env if set, else <rom_dir>/../<sub>.
std::filesystem::path dump_dir(const std::string& rom_dir, const char* env, const std::filesystem::path& sub);

// Pass recording of the opening (secret-of-evermore-re tools/field/intro_trace.py, passes.txt with quake sh):
// EVERMORE_INTRO_TRACE, else <rom_dir>/../intro/trace2.
std::filesystem::path intro_trace_dir(const std::string& rom_dir);

// true if path exists. Else it reports the running case with skip() as skipped (what and path in the text)
// and returns false; the case then returns: if (!require_dump(p, "PPU dumps")) return;
bool require_dump(const std::filesystem::path& path, const std::string& what);
// std::getline for the text files of the recordings: they are written on Windows, whose CR stays elsewhere.
bool read_line(std::istream& in, std::string& line);

// Commands of the SNES CPU to the sound driver from a port log (lines "frame=F port=P value=V ..."): per
// write to port 3 one, with the last written ports 0 and 1, for frames from up to before end. Without the
// commands engine/audio itself sends for a song (upload $0E, $02, start $06). Empty without a file.
std::vector<SoundCommand> load_port_commands(const std::filesystem::path& path, int from, int end);

// nmi.txt of a title dump (secret-of-evermore-re docs/title.md, "Lost ticks"): per frame F the NMI before it, tick t
// ($0B19), whether the pass was finished then (finalize, $D9 and $0F3C free) and how many CGRAM jobs it took.
// Ordered by frame; empty without a file.
struct NmiLine {
    int frame = 0;
    bool done = true;
    std::uint32_t tick = 0;
    int cgram_pending = 0;
};
std::map<int, NmiLine> load_nmi(const std::filesystem::path& path);

// Checkpoint of the slice oracle that lies in a song change: comparable only with ops.txt beside passes.txt.
inline constexpr int kSongLoadCheckpoint = 58;

// Frame and tick per pass (recording of the original or run of the engine), to convert frames into ticks: the
// engine does not reproduce lost ticks (docs/plan.md), so the comparison is tick by tick. A pass begins
// after the NMI of its frame; what happens or is to be seen in frame F belongs to the last pass that has
// begun by F, frames_after frames after its start (waits inside the pass or lost ticks after it).
class PassClock {
public:
    void add(int frame, std::uint32_t tick) { passes_.push_back({frame, tick}); }  // in run order
    // Clock from nmi.txt: frame F shows the state of tick t.
    static PassClock from_nmi(const std::map<int, NmiLine>& nmi) {
        PassClock c;
        for (const auto& [f, line] : nmi) c.add(f, line.tick);
        return c;
    }
    // Clock from a pass recording (lines "frame tick-hex ...", e.g. intro/trace2/passes.txt); empty without a file.
    // If ops.txt lies beside it (lines "frame tick-hex address command slot"), the clock also knows the song changes.
    static PassClock from_passes(const std::filesystem::path& path);
    // Command MUSIC in frame frame of tick tick: while $8CDABF uploads the song, the NMI is off ($8CDAD7
    // STZ $4200), the picture stays at the state of that frame. resume: frame of the next command of the same tick,
    // from there the pass goes on (without one: up to the next pass). The engine does not reproduce the loading time
    // (docs/plan.md); at() therefore does not count the loading frames.
    void add_song_load(std::uint32_t tick, int frame, int resume = std::numeric_limits<int>::max()) {
        song_loads_[tick] = {frame, resume};
    }
    bool knows_song_loads() const { return !song_loads_.empty(); }
    bool empty() const { return passes_.empty(); }
    std::uint32_t first_tick() const { return passes_.empty() ? 0 : passes_.front().tick; }
    int last_frame() const { return passes_.empty() ? 0 : passes_.back().frame; }
    struct At {
        std::uint32_t tick = 0;
        int frames_after = 0;
    };
    // false if no pass has begun by frame.
    bool at(int frame, At& out) const {
        const auto it =
            std::upper_bound(passes_.begin(), passes_.end(), frame, [](int f, const Pass& p) { return f < p.frame; });
        if (it == passes_.begin()) return false;
        out = {std::prev(it)->tick, frame - std::prev(it)->frame};
        if (const auto load = song_loads_.find(out.tick); load != song_loads_.end() && frame > load->second.frame)
            out.frames_after -= std::min(frame, load->second.resume) - load->second.frame;
        return true;
    }
    // Frame in which the pass with counter value tick began. The counter grows by one per pass; before the
    // first and after the last entry every frame brings a pass (no lost ticks).
    // Without entries (recording missing) there is no answer.
    std::optional<int> frame_of(std::uint32_t tick) const {
        if (passes_.empty()) return std::nullopt;
        const Pass& first = passes_.front();
        const Pass& last = passes_.back();
        if (tick <= first.tick) return first.frame - static_cast<int>(first.tick - tick);
        if (tick >= last.tick) return last.frame + static_cast<int>(tick - last.tick);
        const auto it = std::lower_bound(passes_.begin(), passes_.end(), tick,
                                         [](const Pass& p, std::uint32_t t) { return p.tick < t; });
        return it->frame;
    }
    // Frames the original needed more than ticks up to frame (frame - tick, from the first entry):
    // lost ticks and waits. 0 before the first and after the last entry.
    int lost(int frame) const {
        At a;
        if (!at(frame, a) || frame > passes_.back().frame) return 0;
        return (frame - passes_.front().frame) - static_cast<int>(a.tick - passes_.front().tick);
    }

private:
    struct Pass {
        int frame;
        std::uint32_t tick;
    };
    std::vector<Pass> passes_;
    struct SongLoad {
        int frame, resume;
    };
    std::map<std::uint32_t, SongLoad> song_loads_;  // tick -> MUSIC command and end of the load
};

}  // namespace evermore::test

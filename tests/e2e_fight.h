#pragma once
// The first fight in the run test (tests/test_e2e.cpp) against the recording fight/p5 from checkpoint 73 (call in the
// head of tests/test_fight.cpp): after every pass song, weapon, values, counters, reward and figure chain, plus the
// sounds $04 and $30 with their frame. Without the sounds of the ring menu.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include "core/span.h"

#include "core/bytes.h"
#include "fight_frames.h"
#include "scene/sound_command.h"

namespace evermore::test {

class FirstFightCheck {
public:
    bool load(const std::filesystem::path& dir);  // frames.bin and snd.txt
    bool loaded() const { return !sounds_wanted_.empty(); }
    // The observed values of one image.
    static std::vector<std::uint32_t> watch(Bytes wram);
    // After a pass: got against the end of frame frame in the recording.
    void pass(int frame, const std::vector<std::uint32_t>& got);
    // The new sound commands of the map (all: all so far). The running pass began in frame pass_original of the
    // original and in our own frame pass_own.
    void sounds(evermore::span<const SoundCommand> all, int pass_original, int pass_own);
    void report() const;

private:
    struct Sound {
        int frame = 0;
        int cmd = 0, param = 0;
        bool operator==(const Sound& o) const { return frame == o.frame && cmd == o.cmd && param == o.param; }
        bool operator!=(const Sound& o) const { return !(*this == o); }
    };
    static bool counted(int frame);

    FightFrames frames_;
    std::vector<Sound> sounds_wanted_, sounds_got_;
    std::size_t seen_ = 0;
    int passes_ = 0, bad_ = 0;
    std::string first_;
};

}  // namespace evermore::test

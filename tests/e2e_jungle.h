#pragma once
// The jungle (maps 56 and 92) tick by tick in the run test (tests/test_e2e.cpp): after every pass the figures of the
// drawing chain against the recording of the passes (field/trace-s11/passes.txt, format in secret-of-evermore-re
// tools/mesen/intro_trace.lua): position, cell word, metasprites, +$10, +$12 and facing. From the recording
// fight/jungle-s11 also: the random value before the figures of every pass (rng.txt, combat_probe.py; the idle loop
// keeps turning it after the end of the frame, trace.csv is not enough here), how far the idle loop gets in the frame
// (search.txt, tools/oracle/search_count.py), from frames.bin once the timer $0E9A, the holders of the boy and the
// projectiles: the boy throws the stick to the dog ($90DEBF).
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include "core/bytes.h"
#include "fight_frames.h"

namespace evermore::test {

// The maps with these seams: the southern jungle (56) and the map of the raptors behind it (92).
constexpr bool e2e_jungle_map(int map) {
    return map == 56 || map == 92;
}

class JungleCheck {
public:
    bool load(const std::filesystem::path& passes);
    void load_rng(const std::filesystem::path& rng);  // without a file rng_before stays empty
    // The four words before the first draw of the figures in the last frame from from up to before to that has any
    // (format of set_trace_rng).
    std::optional<std::uint64_t> rng_before(int from, int to) const;
    void load_search(const std::filesystem::path& search) { search_ = load_idle_search(search); }
    std::optional<IdleSearch> search(int frame) const;  // idle loop of the frame
    bool load_frames(const std::filesystem::path& frames);
    std::optional<std::uint16_t> timer(int frame) const;  // $0E9A at the end of the frame (frames.bin)
    bool loaded() const { return !want_.empty(); }
    // The figures of an image as "address:x/y/+$3C/top/bottom/+$10/+$12/+$22", separated by commas.
    static std::string figures(Bytes wram);
    // After the pass with counter tick: got against the start of the next one in the recording.
    void pass(std::uint32_t tick, Bytes wram_before);
    // Number of scripts holding the boy (+$3E), after the pass against the end of frame frame.
    void refs(int frame, Bytes wram_before);
    int ref_passes() const { return ref_passes_; }
    int ref_bad() const { return ref_bad_; }
    const std::string& ref_first() const { return ref_first_; }
    // The effect list ($6387) after the pass against the end of frame frame, in which it ends in the original: counted
    // and compared when a slot is in use on one of the two sides.
    void shots(int frame, Bytes wram_before);
    // Every figure of the chain word by word (up to +$8C, without the sort key +$84) after the pass against the end of
    // frame, and the two words of the low HP warning, with timer also $0E9A (only once the seam has set it,
    // docs/slice/takt.md).
    void blocks(int frame, Bytes wram_before, bool timer);
    int block_passes() const { return block_passes_; }
    int warning_bad() const;  // differences in the words of the low HP warning
    int block_bad() const { return static_cast<int>(block_fields_.size()); }
    std::string block_report() const;  // the differing fields, each with its count and first difference
    int timer_passes() const { return timer_passes_; }
    int timer_bad() const { return timer_bad_; }
    const std::string& timer_first() const { return timer_first_; }
    int passes() const { return passes_; }
    int bad() const { return bad_; }
    const std::string& first() const { return first_; }
    int shot_passes() const { return shot_passes_; }
    int shot_bad() const { return shot_bad_; }
    const std::string& shot_first() const { return shot_first_; }

private:
    std::map<std::uint32_t, std::string> want_;  // tick -> field ent= of the line
    std::map<int, std::uint64_t> rng_;           // frame -> random value before the figures
    std::map<int, IdleSearch> search_;           // frame -> idle loop
    FightFrames frames_;
    int passes_ = 0, bad_ = 0;
    int ref_passes_ = 0, ref_bad_ = 0;
    int shot_passes_ = 0, shot_bad_ = 0;
    struct FieldDiff {
        int count = 0;
        std::string first;
    };
    std::map<std::string, FieldDiff> block_fields_;  // "4E89+3E" -> differences
    int block_passes_ = 0, timer_passes_ = 0, timer_bad_ = 0;
    std::string timer_first_;
    std::string first_, ref_first_, shot_first_;
};

}  // namespace evermore::test

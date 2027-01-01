#pragma once
// The run of the engine with the inputs of the slice oracle (engine/game, without window and sound) with the data
// it needs: for the acceptance per checkpoint (tests/test_e2e.cpp) and the playthrough from the victory on
// (tests/test_playthrough.cpp). Inputs and ticks: head of tests/test_e2e.cpp.
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "core/span.h"

#include "core/bytes.h"
#include "e2e_fight.h"
#include "e2e_jungle.h"
#include "e2e_trace.h"
#include "fight_frames.h"
#include "game/field_stage.h"
#include "game/game.h"
#include "game/game_data.h"
#include "game/scene_carry.h"
#include "script/memory.h"
#include "support.h"

namespace evermore::test {

// Map 70 tick by tick: figure (boy_x, boy_y) and camera after every pass against trace.csv, mandatory up to this
// frame of the oracle (checkpoint 78; from 20157 the ring menu). In it the run of the boy over the searched trail
// ($6C).
inline constexpr int kE2eFieldTaktUntil = 20155;
inline constexpr int kE2eFightStart = 21239;  // first frame of the recording with a pass after the ring menu

inline constexpr std::size_t kWramFigurePhase = 0x0F38;  // frame counter of the figure loop ($8FAF7B)
// Flight of the escape capsule (Mesen recording from checkpoint 101): first pass of the flight loop $80C284 in frame
// 24328, the frame counter $0100 stood at $5B51 at set up (the original does not count it while loading the song).
// Up to checkpoint 105 (frame 24846) it counts frame by frame from the start of the flight.
inline constexpr int kE2eFlightFirstPass = 24328, kE2eFlightUntil = 24846;
inline constexpr std::uint16_t kE2eFlightNmiCount = 0x5B51;
// In the jungle the frame counter $0100 of the original lags behind the frame by this much (checkpoints 106 to 133): it
// does not count while loading songs and runs on at the change to map 92. The blinking of the continue mark in the
// texts depends on it ($8CA60F).
inline constexpr int kE2eJungleNmiLag = 1066;
// A checkpoint this short before the next pass counts from its start (E2eRun::run_to_field).
inline constexpr int kE2eNearNextPass = 4;
inline constexpr int kE2eJungleFirstPass = 25083;  // first pass after loading the map
// Figure of the boy ($4EA3, $4EA5 = block $4E89 + $1A, + $1C; columns boy_x, boy_y in trace.csv) and camera ($59, $5B).
inline constexpr std::size_t kWramBoyX = 0x4EA3, kWramBoyY = 0x4EA5, kWramCamX = 0x0059, kWramCamY = 0x005B;

// Lost frames of the title up to frame F from title/oracle/nmi.txt (per frame: frame, finished, tick): F - tick grows
// by one for every lost tick. Up to checkpoint 16 the slice run has the same ticks (WRAM $0B19 of checkpoints 11 to
// 16 = tick in nmi.txt + 1); after START the key press counts (0).
struct TitleLag {
    PassClock clock;
    int lost(int frame) const { return frame >= kSliceStartStep ? 0 : clock.lost(frame); }
};

// Game state of the scene as a WRAM image, as far as it keeps one (opening: memory of the VM, map with player figure).
evermore::span<const std::uint8_t> scene_memory(const evermore::game::Scene& s);

// Ticks between the checkpoints: INIDISP of every frame against trace.csv (brightness and blanking show fades and
// scene changes), per scene the first deviating frame and the number of frames. Report only.
struct Takt {
    struct Entry {
        int first = -1, got = 0, want = 0, count = 0;
    };
    std::map<std::string, Entry> scenes;
    std::vector<std::string> order;

    void check(const evermore::game::Scene& s, const Trace& t);
    void report() const;
};

// The run with the inputs of the oracle, frame by frame up to a target.
class E2eRun {
public:
    E2eRun(const evermore::game::GameData& data, const Trace& trace, const FightFrames& fight,
           FirstFightCheck& first_fight, evermore::game::IntroSeam seam);
    // Entry in the middle of the run: the first scene is the map from the dump of a checkpoint, with the same seams.
    // Then align_to with its frame and tick.
    E2eRun(const evermore::game::GameData& data, const Trace& trace, const FightFrames& fight,
           FirstFightCheck& first_fight, std::unique_ptr<evermore::game::FieldStage> first);
    // A frame with keys of its own instead of the oracle's (behind the recording, tests/test_playthrough.cpp).
    void step_with(std::uint16_t pad);

    // Check per pass including random value and path search in the jungle, nullptr without.
    JungleCheck* jungle = nullptr;

    // First stop of a script VM (opening or map) with its frame, empty without a stop: from then on no script runs.
    const std::string& halt() const { return halt_; }

    // Until the scene stands at frame target; frame limit against standing scenes (end of BootScene without START).
    void run_to(int target);
    // In the opening tick by tick (the engine loses no ticks there, docs/plan.md): until the tick that is at.tick in
    // the recording (counted from its first pass first_tick) has begun, and at.frames_after frames after it, at most
    // until the next pass begins (whose NMI shows the state after at.tick). If the opening ends after at.tick before
    // at.frames_after frames are over (its last tick), the frames go on counting in the map. false if the run leaves
    // the opening before at.tick or does not get there by frame limit.
    bool run_to_intro(const PassClock::At& at, std::uint32_t first_tick, int limit);
    const evermore::game::Scene& scene() const { return game_.flow().scene(); }
    // Frame of the checkpoint last approached: that of the scene, or an earlier one (run_to_field).
    const evermore::PpuState& picture() const { return held_ ? *held_ : scene().ppu(); }
    // Map 70 got the handover of the regularly ended opening (FieldStage::handed_over), not the
    // fallback of the run.
    bool intro_handed_over() const { return intro_end_ == IntroEnd::HandedOver; }
    // Handover from the name entry to the opening (game state), nullptr as long as there was none.
    const evermore::game::SceneCarry* name_carry() const { return name_carry_.get(); }
    void report() const;
    // After the opening: the original is later by the ticks it lost there. The clock aligns itself to
    // the last checkpoint of the opening (oracle_frame = frame of the oracle that the scene shows now, base_tick = its
    // counter $0B19); after that the map runs tick by tick: step n of the engine is pass base_tick + n of
    // the original, and a checkpoint or a key in frame F of the oracle belongs to the pass that had begun by F
    // (clock, recording of the passes from the savestate of checkpoint 72, tools/field/intro_trace.py).
    void align_to(int oracle_frame, const PassClock* clock, std::uint32_t base_tick);
    bool has_field_clock() const { return field_clock_ != nullptr; }
    bool has_fight() const { return fight_.at(kE2eFightStart) != nullptr; }
    // The recording of the jungle (random value and path search) is there.
    bool has_jungle() const { return jungle && jungle->search(kE2eJungleFirstPass).has_value(); }
    // Does the clock of the map have the frame? Then run_to_field counts ticks: scripts wait frames without a pass.
    bool field_clock_covers(int oracle_frame) const;
    bool run_to_field(int oracle_frame, int limit);
    // Frame of the oracle in flight: runs up to its start and then frame by frame; false if none begins by limit.
    bool run_to_flight(int oracle_frame, int limit);
    int oracle_ahead() const { return oracle_ahead_; }
    // Frame of the oracle and script of the first button trigger the map recognized (-1 until then).
    int trigger_frame() const { return trigger_frame_; }
    std::uint16_t trigger_script() const { return trigger_script_; }
    int field_ticks() const { return field_ticks_; }
    int field_bad() const { return field_bad_; }
    const std::string& field_first() const { return field_first_; }
    // Frame of the engine that shows the state the original shows in frame oracle_frame.
    int engine_frame_at(int oracle_frame) const;
    // Frame of the oracle whose keys the step to frame engine_frame of the engine reads (pass base_tick + n).
    int oracle_frame_of(int engine_frame) const;
    // In the ring menu and its pages there are no passes: frame of the engine for the frame of the oracle, counted
    // frame by frame from the last pass, like the keys (input_frame).
    int menu_frame_at(int oracle_frame) const {
        return pass_frame_ + oracle_frame - oracle_frame_of_tick(field_ticks_run());
    }

private:
    // Passes of the scene since the alignment ($0B19) and the frame in which the original began the n-th of them.
    std::uint32_t field_ticks_run() const { return peek_u32(scene_memory(scene()), script::kTick) - field_own_tick_; }
    int oracle_frame_of_tick(std::uint32_t n) const { return field_clock_->frame_of(field_base_tick_ + n).value_or(0); }
    // Figure and camera in the image of the map, empty without it.
    std::optional<std::array<int, 4>> field_state() const;
    void step();
    void advance();  // one frame with the keys in pad_
    void note_halt(const evermore::game::Scene& now);

    // Frame of the oracle whose keys the next step reads. In the ring menu there are no passes: a step
    // is a video frame, counted from the last pass.
    int input_frame(const evermore::game::Scene& s) const;
    void note_trigger(const evermore::game::Scene& now);
    // Figure and camera after pass pass against trace.csv: in the original that is at the end of the frame before the
    // next pass begins.
    void check_field_tick(const std::array<int, 4>& got, std::uint32_t pass);
    // Random value of the original before the figures of a pass (it keeps turning it in the idle loop, the paths of
    // the figures depend on it): from trace.csv the state they ran with. If the pass waits frames, they run in the
    // last frame before the next one.
    // In the jungle there is also once the state of the timer $0E9A: its sequence draws twice ($8FDBE3, $8FDBF0)
    // before the figures. Open: up to the jungle the engine counts it differently from the original
    // (docs/architecture.md).
    void feed_rng(script::Vm& vm);
    // Path search of the idle loop: as far as in the original where the fight recording has the frame, in the jungle
    // as many times as counted there, else one round as in the game.
    bool search(evermore::span<const std::uint8_t> wram, int done) const;
    static evermore::game::GameSetup setup(evermore::game::IntroSeam seam, PassSeam map_seam, SearchSeam search_seam);
    evermore::game::GameSetup own_setup(evermore::game::IntroSeam seam);
    std::unique_ptr<evermore::game::Scene> seamed(std::unique_ptr<evermore::game::FieldStage> stage);
    const Trace& trace_;
    const FightFrames& fight_;
    FirstFightCheck& first_fight_;
    const evermore::game::KeyMap map_ = evermore::game::KeyMap::defaults();
    std::uint16_t pad_ = 0;
    evermore::game::Game game_;
    evermore::debug::KeyDown keys_;
    Takt takt_;
    enum class IntroEnd : std::uint8_t { Running, HandedOver, Fallback } intro_end_ = IntroEnd::Running;
    int intro_end_frame_ = 0;
    int oracle_ahead_ = 0;
    const PassClock* field_clock_ = nullptr;
    std::uint32_t field_base_tick_ = 0;
    int field_base_frame_ = 0;
    int pass_frame_ = 0;  // own frame in which the last pass began
    int field_ticks_ = 0, field_bad_ = 0;
    std::uint32_t field_own_tick_ = 0;  // $0B19 of the scene at the alignment
    int trigger_frame_ = -1;
    std::uint16_t trigger_script_ = 0;
    std::string field_first_;
    std::shared_ptr<const evermore::game::SceneCarry> name_carry_;
    std::string halt_;
    bool timer_set_ = false;
    bool intro_seen_ = false;
    std::uint32_t begun_tick_ = ~0u;
    int flight_start_ = -1;
    std::optional<evermore::PpuState> held_;
    int begun_frame_ = 0;
};

// Everything the run test reads.
struct E2eData {
    Trace trace;
    std::vector<Checkpoint> cps;
    PassClock intro_clock;  // passes of the opening (as tests/test_intro.cpp), without them by frames
    PassClock field_clock;  // passes of map 70 from checkpoint 72 (docs/slice.md)
    TitleLag lag;
    std::vector<std::uint8_t> rom;
    std::vector<std::uint8_t> name_wram;  // checkpoint 20: name entered, the opening begins right after
    FightFrames fight;                    // recording of the first fight (fight/s7), may be missing
    FirstFightCheck first_fight;          // recording from checkpoint 73 (fight/p5), may be missing
    JungleCheck jungle;                   // jungle (field/trace-s11, fight/jungle-s11), may be missing
};

// false with skip() when something needed is missing.
bool load_e2e_data(const std::string& rom_dir, E2eData& d);
// Test seam (game/flow.h, IntroSeam): the opening gets frame counter $0F38 and pass counter $0B19 of the original at
// checkpoint 20, everything else from its own handover. The counter is read on map 70 by the blinking while loading
// ($8F953F).
evermore::game::IntroSeam title_phase_seam(evermore::span<const std::uint8_t> original);
// Runs up to checkpoint c; target is the own frame that shows it. false if the run does not get there.
bool run_to_checkpoint(E2eRun& run, const E2eData& d, const Checkpoint& c, int& target);

}  // namespace evermore::test

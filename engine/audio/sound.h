#pragma once
// Engine audio: the sound chip (audio/apu) with a recreation of the sound driver (audio/driver), controlled as in the
// game via the four ports and the upload through the driver's loader. The game logic reports what the SNES CPU sends
// and when it sends. The sound chip runs only as far as anyone drives it: run_until() with take_samples() (that is how
// the engine, one logic step at a time, game/game_audio.h) or render() (as many samples as requested). The methods lock
// themselves.
//
// The time base is the SNES master clock since power-on (PAL 21.28 MHz, 425568 per frame). The sound chip runs with
// its own crystal; time points are converted to its ticks via kClockRatio, as in Mesen2. Songs thus play at
// the tempo of the original, regardless of how many logic steps run per second (steps_master).
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "audio/apu.h"
#include "audio/driver.h"
#include "audio/song_data.h"

namespace evermore::audio {

// Sound chip output rate: 24.607 MHz / 768 (Mesen2 and most consoles, target 32000 Hz).
constexpr int kSampleRate = 32040;
// PAL frame: 312 lines of 1364 master clocks each.
constexpr std::uint64_t kMasterPerFrame = 425568;
// Frame F begins at the end of frame F - 1, as the oracle counts (docs/slice.md): start of the blanking interval in
// line 225. Verified against the port protocols of the slice run up to injection point 8: every write access of frame F
// lies in [frame_master(F), frame_master(F + 1)) (tests/test_audio_slice.cpp). Frame 0 begins at power-on.
constexpr std::uint64_t kVblankMaster = 225 * 1364;

constexpr std::uint64_t frame_master(int frame) {
    return frame < 1 ? 0 : static_cast<std::uint64_t>(frame - 1) * kMasterPerFrame + kVblankMaster;
}

// Master clock of the PAL SNES per second.
constexpr std::uint64_t kMasterHz = 21281370;

// Master ticks for steps logic steps at hz steps per second. 50 Hz is the European version: one step is
// exactly one PAL frame (kMasterPerFrame, not kMasterHz / 50), only then does the audio match the original. Other rates
// run in real time: the music keeps its tempo and the sounds align with the frame.
constexpr std::uint64_t steps_master(int hz, std::uint64_t steps) {
    return hz == 50 ? steps * kMasterPerFrame : steps * kMasterHz / static_cast<std::uint64_t>(hz);
}

// Sound chip clock counter value (half SPC700 ticks) at master clock mc.
inline std::uint64_t apu_cycle(std::uint64_t mc) {
    return static_cast<std::uint64_t>(static_cast<double>(mc) * kClockRatio);
}

// Duration of loading a song (command $0E to entry point $0700) in master ticks, a linear approximation over the
// 16 song switches of the Slice run (entry points 4 to 19): 1003 per byte plus 8530447 (20 frames). Deviation up to
// 0.34 frames, since the SNES CPU is interrupted by NMI and VBlank during this; the pause is silent, it only shifts the
// song start (audio_play_song_estimate).
constexpr std::uint64_t kUploadMasterPerByte = 1003;
constexpr std::uint64_t kUploadMasterBase = 8530447;
// Command $02 after the entry point, in half SPC ticks (title screen, Mesen2 offset s1). In the Slice run it comes 0 to
// 12 half ticks later, after song 23 (entry point 9) 511. Command $06 (start song, parameter song - 1) after command
// $02, in master ticks: in the Slice run 3071270 to 3072654 (7.2 frames); here the value for the title screen.
constexpr std::uint64_t kCommand06Delay = 3072572;
constexpr std::uint64_t kCommand02Delay = 41616;

// Field order by context rather than by size; the few padding bytes of a single object don't matter.
// NOLINTNEXTLINE(clang-analyzer-optin.performance.Padding)
class Sound {
public:
    // Sound chip in the post-power-on state (sound RAM 0, DSP reset: FLG behaves as $E0).
    explicit Sound(SongBank songs) : songs_(std::move(songs)) { apu_.dsp.reset(); }

    // A command from the SNES CPU such as $8C8527: parameters on port 0 and 1, the running counter on port 2, the
    // command on port 3, starting at master clock mc. The counter starts at 2 after each load. Commands
    // are sent out in order of calls: on-time ones at their tick, as in the original. Late ones (mc already
    // passed) and those whose tick does not fall after the previous one's accesses (several in the same logic step, or
    // while a song is loading), only once the driver has accepted the previous one (counter at $ED), like the SNES CPU,
    // which waits for it. See release_commands. offsets: master cycles of the four write accesses after mc (default
    // as usually in the game, $8C8527: 0, 42, 96, 102; depending on the caller, also 0, 42, 136, 142 or 0, 82, 136,
    // 142).
    using PortOffsets = std::array<std::uint16_t, 4>;
    static constexpr PortOffsets kPortOffsets = {0, 42, 96, 102};
    void command(std::uint64_t mc, std::uint8_t cmd, std::uint8_t p0 = 0, std::uint8_t p1 = 0,
                 PortOffsets offsets = kPortOffsets);

    // Single write access to port 0..3; target = master cycle * kClockRatio (for the check against the
    // oracle, whose log contains target).
    void write_port(double target, int port, std::uint8_t value);

    // End of an upload (command $0E has dispatched the driver into the loader): at cycle count cycle, the
    // sound RAM holds the data for song song (song < 0: only the driver image); the driver starts at $0700.
    void upload_done(std::uint64_t cycle, int song);

    // Start song song as the game does ($8C8581) at master cycle mc: command $0E, upload, then command $02 and from
    // song 1 $06 with song - 1 (this way in all 16 song changes of the Slice run). The music volume ($61) is set after
    // the upload to $FF (driver $109F); a command $28 is then sent by the scene itself. The duration of the upload
    // depends on the SNES-CPU program and is estimated here (upload_master()); with exact times from the game logic,
    // use upload_done() and command() separately. Prerequisite: the driver is loaded (upload_done(cycle, -1)
    // beforehand); otherwise false and an entry in the log, nothing scheduled. If the loading of a song is still in
    // progress, it begins only after its start: the game does not return from the loader beforehand.
    bool play_song(std::uint64_t mc, int song);
    // Whether the scheduled upload still has to reach its start command at master cycle mc.
    bool song_loading(std::uint64_t mc) const;
    // Start the already requested positive song again using its resident data.
    void restart_song(std::uint64_t mc, int song);
    // Estimated duration of the upload of song song in master cycles (kUploadMasterBase, kUploadMasterPerByte).
    std::uint64_t upload_master(int song) const;

    // For scenes: command or song in frame F (offset: master cycles after frame start, where the game logic sends).
    void send(int frame, std::uint8_t cmd, std::uint8_t p0 = 0, std::uint8_t p1 = 0, std::uint64_t offset = 0) {
        command(frame_master(frame) + offset, cmd, p0, p1);
    }
    bool play_song_at(int frame, int song) { return play_song(frame_master(frame), song); }

    // Generate frames stereo samples (L, R).
    void render(std::int16_t* lr, std::size_t frames);
    // After run_until(until), copy into out the uncollected stereo samples (L, R) produced up through cycle count
    // until. The sound chip may be ahead: some driver work runs in one chunk of up to 150 ms (clearing the echo buffer
    // after command $02). Samples beyond cycle until remain for the next call.
    void take_samples(std::vector<std::int16_t>& out, std::uint64_t until);

    // Take over the entire state of the sound chip, driver, and queues (snapshot, without the samples). from must
    // be built from the same sound data; on_enter is left unchanged.
    void load_state(const Sound& from);

    // The player's volumes in percent, at any time (Driver::set_music_volume). load_state keeps them.
    void set_music_volume(int percent) { driver_.set_music_volume(percent); }
    void set_effects_volume(int percent) { driver_.set_effects_volume(percent); }
    // Songs silent, effects stay (Driver::mute_music).
    void mute_music(bool muted) { driver_.mute_music(muted); }

    // First original address of a driver path not yet implemented (0 = none).
    std::uint16_t unsupported_pc() const { return driver_.unsupported_pc(); }

    // For testing: sound chip state, commands not yet sent, and run up to a cycle counter value.
    Apu& apu() { return apu_; }
    std::size_t queued_commands() const { return commands_.size(); }
    Driver& driver() { return driver_; }
    void run_until(std::uint64_t cycle);
    // For testing: after loading, immediately before the driver entry point (sound RAM complete, cycle = end).
    std::function<void()> on_enter;

private:
    struct Entry {
        std::uint64_t cycle;
        int song;
    };
    struct Command {
        std::uint64_t mc;
        std::uint8_t values[4];  // Port 0..3
        PortOffsets offsets;
        bool starts_song;  // with its acceptance a song starts: the next one waits for it
    };

    void queue_command(std::uint64_t mc, std::uint8_t cmd, std::uint8_t p0, std::uint8_t p1, PortOffsets offsets,
                       bool starts_song = false);
    bool previous_accepted();  // the driver has accepted the previous one (counter in $ED) or stays silent too long
    void queue_upload(std::uint64_t cycle, int song);
    void post_port(double target, int port, std::uint8_t value);
    void release_commands();
    bool effect_missing(const Command& c, int song) const;  // plays an effect that song has no data for
    int song_at(double cycle) const;                        // song loaded at that time
    void report_unsupported();
    void enter(const Entry& e);
    void boot_loader_copy();
    void boot_leftovers();
    void step_until(std::uint64_t cycle);

    const SongBank songs_;
    Apu apu_;
    Driver driver_{apu_};
    int loaded_song_ = -1;                 // song of the last upload, -1: none, or a loaded dump
    std::vector<Entry> entries_;           // Pending upload completion events, sorted by cycle
    std::deque<Command> commands_;         // Commands not yet issued to the ports, in call order
    std::optional<std::uint8_t> awaited_;  // Counter of the last issued command, until the driver accepts it
    std::uint64_t awaited_since_ = 0;      // Cycle counter value from which awaited_ applies
    double written_until_ = 0;             // Cycle of the last port access of the last issued command
    bool after_song_start_ = false;        // the last issued command starts a song
    std::uint64_t loader_free_ = 0;        // Master tick at which the most recently requested song was started
    bool driver_queued_ = false;           // upload_done(…, -1) already called
    std::uint64_t spc_pos_ = 0;            // Catch-up position of the SPC for port timepoints (port_visible_at)
    std::uint8_t counter_ = 1;             // Last sent counter
    std::size_t read_ = 0;                 // Samples already fetched in apu_.samples
    bool reported_ = false;                // Untraced path already logged
    mutable std::mutex mutex_;
};

}  // namespace evermore::audio

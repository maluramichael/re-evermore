#pragma once
// Sound of the flow: the rebuilt sound driver (audio::Sound) via re::AudioOutput (anvil: DirectSound, else SDL2).
//
// One time source, the logic (HANDBUCH.md section 28): the sound chip only advances with step(), per logic step by
// exactly one tick length (audio::steps_master: one PAL frame at 50 Hz, a sixtieth of a second at 60 Hz), and what
// the scene sends in a step counts from that step on. The sound keeps no frame numbers of its own, it only counts
// the steps since the last reset(). Pause, menu and loading make no step and are therefore silent.
//
// reset() knows two states, both prepared once at start and then only copied. At power on (flow at the start of
// the logo) the sound loads driver and song 0 during the first frames like the original (audio/title_sound up to
// frame 379, checked bit-exact). After a jump into the middle this has already happened (snapshot).
//
// Threads: all methods are called by the logic thread; only it touches the sound chip. The output thread reads
// only from the bounded buffer (audio/sample_buffer.h, locks itself).
//
// In background mode (and so in all tests) everything stays silent: no device, no sound data.
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "audio/sample_buffer.h"
#include "audio/sound.h"
#include "game/clock.h"
#include "game/sound_sink.h"
#include "game/volumes.h"
#include "re/audio_output.h"

namespace evermore::game {

// Stereo samples per second at hz logic steps (SampleBuffer, output device, recording).
int output_rate(int hz);

// The settings of the output device: silent in background mode.
re::AudioOutputOptions output_options();

class GameAudio final : public SoundSink {
public:
    // Takes the sound data from the ROM once (audio::extract_songs); after that the sound no longer reads the ROM.
    // device = false (tests): sound without an output device, also in background mode, fetched via samples().
    // logic_hz: logic steps per second, as the flow counts them (-hz).
    // demanded: prepare the sound chip in background mode too (-showcase-sound); the device stays closed there anyway.
    explicit GameAudio(const std::vector<std::uint8_t>& rom, bool device = true, int logic_hz = kDefaultLogicHz,
                       bool demanded = false);
    ~GameAudio() override = default;
    GameAudio(const GameAudio&) = delete;
    GameAudio& operator=(const GameAudio&) = delete;

    // Newly built, the sound is as after reset(true).
    void reset(bool power_on) override;
    void command(const SoundCommand& c) override;
    void song(int song) override;
    void restart_song(int song) override;
    bool song_loading() const override;
    void step(bool hushed) override;

    // The player's volumes in percent, 0 to 100, also while a song plays; reset() keeps them.
    void set_volumes(const Volumes& v) {
        set_music_volume(v.music_percent());
        set_effects_volume(v.effects_percent());
    }
    void set_music_volume(int percent) {
        if (sound_) sound_->set_music_volume(percent);
    }
    void set_effects_volume(int percent) {
        if (sound_) sound_->set_effects_volume(percent);
    }
    // Music off, effects on (-showcase-nomusic).
    void mute_music(bool muted) {
        if (sound_) sound_->mute_music(muted);
    }

    bool audible() const { return audible_; }
    audio::Sound* sound() { return sound_.get(); }  // nullptr: silent
    audio::SampleBuffer& samples() { return buffer_; }
    // Sound time since reset(): stereo samples that the steps have delivered (also the silent ones in time lapse).
    std::uint64_t delivered() const { return delivered_; }

private:
    // Master clock of the running logic step: its commands then go out. It is one step ahead of the sound chip, so
    // that they are on time as in the original.
    std::uint64_t now() const;

    const int hz_;
    std::unique_ptr<audio::Sound> power_on_;  // state at power on, never played
    std::unique_ptr<audio::Sound> loaded_;    // snapshot after the upload, never played on
    std::unique_ptr<audio::Sound> sound_;     // nullptr: silent
    audio::SampleBuffer buffer_;
    std::vector<std::int16_t> step_samples_;  // samples of one step on the way into the buffer
    std::uint64_t steps_ = 0;                 // logic steps since reset()
    int loaded_frame_ = 0;                    // PAL frame at which loaded_ stands
    int start_frame_ = 0;                     // PAL frame from which steps_ counts
    std::uint64_t delivered_ = 0;             // stereo samples since reset()
    bool playing_ = false;                    // a song is playing
    bool audible_ = false;
    std::optional<re::AudioOutput> out_;  // last: destroyed first, stopping the output thread
};

}  // namespace evermore::game

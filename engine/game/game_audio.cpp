#include "game/game_audio.h"

#include <cmath>
#include <string>

#include "audio/title_sound.h"
#include "core/background.h"
#include "core/log_line.h"

namespace evermore::game {
namespace {

// Power on reaches up to here: driver and song 0 are loaded (entry 3 in frame 377), song 1 only follows with
// frame 422. After the entry the driver still sets itself up (echo buffer): the snapshot after it is therefore
// only at frame 386.
constexpr int kBootDoneFrame = 380;
// Frame in which power on begins (the first frame of the logo scene).
constexpr int kPowerOnFrame = 1;

// Last PAL frame that has already begun at clock count cycle.
int frame_at(std::uint64_t cycle) {
    const auto mc = static_cast<std::uint64_t>(static_cast<double>(cycle) / audio::kClockRatio);
    return static_cast<int>((mc - audio::kVblankMaster) / audio::kMasterPerFrame) + 1;
}

// Buffer to the output in stereo samples. Start only with one logic step and one device buffer (measured mostly
// up to 20 ms, under load up to 40 ms), full at a good 100 ms: at most that far the sound can lag the picture.
constexpr std::size_t kOutputPrime = 1280;
constexpr std::size_t kOutputCapacity = 3200;
// How far the device is filled ahead of what is heard, on top of the buffer above. Measured with DirectSound on
// Windows 11: at 48 ms it runs dry about 25 times a second, at 60 to 70 ms now and then under load, from 80 ms on
// never.
constexpr int kDeviceAheadMs = 80;

// The sound chip delivers one sample every 64 SPC700 half clocks.
constexpr double kCyclesPerSample = 64;

}  // namespace

// Samples per second at hz logic steps: the device has to fetch this fast so the buffer neither runs empty nor
// overflows. At 50 Hz slightly below kSampleRate because one step is a PAL frame and not exactly 20 ms.
int output_rate(int hz) {
    const std::uint64_t second = audio::steps_master(hz, static_cast<std::uint64_t>(hz));
    return static_cast<int>(std::lround(static_cast<double>(second) * audio::kClockRatio / kCyclesPerSample));
}

re::AudioOutputOptions output_options() {
    re::AudioOutputOptions options;
    options.background_env = kBackgroundEnv;
    options.silence = re::Silence::InBackground;
    options.ahead_ms = kDeviceAheadMs;
    return options;
}

GameAudio::GameAudio(const std::vector<std::uint8_t>& rom, bool device, int logic_hz, bool demanded)
    : hz_(logic_hz > 0 ? logic_hz : kDefaultLogicHz), buffer_(kOutputCapacity, device ? kOutputPrime : 0) {
    if (device && !demanded && background_mode()) return;  // background mode: no sound (HANDBUCH.md section 18)
    const audio::SongBank songs = audio::extract_songs(rom);
    power_on_ = std::make_unique<audio::Sound>(songs);
    audio::send_title_frames(*power_on_, 0, kBootDoneFrame - 1);
    loaded_ = std::make_unique<audio::Sound>(songs);
    loaded_->load_state(*power_on_);
    loaded_->run_until(audio::apu_cycle(audio::frame_master(kBootDoneFrame)));
    loaded_frame_ = frame_at(loaded_->apu().cycle);
    sound_ = std::make_unique<audio::Sound>(songs);
    reset(true);
    if (!device) return;
    audio::SampleBuffer* b = &buffer_;
    out_.emplace(
        static_cast<std::uint32_t>(output_rate(hz_)),
        [b](std::int16_t* lr, std::size_t frames) { b->pull(lr, frames); }, output_options());
    audible_ = out_->has_output();
    if (!audible_) {  // nobody hears it: no pulling and no sound chip
        out_.reset();
        sound_.reset();
    }
}

std::uint64_t GameAudio::now() const {
    return audio::frame_master(start_frame_) + audio::steps_master(hz_, steps_ + 1);
}

void GameAudio::reset(bool power_on) {
    if (!sound_) return;
    sound_->load_state(power_on ? *power_on_ : *loaded_);
    start_frame_ = power_on ? kPowerOnFrame : loaded_frame_;
    buffer_.clear();
    steps_ = 0;
    delivered_ = 0;
    playing_ = false;
}

void GameAudio::command(const SoundCommand& c) {
    if (!sound_) return;
    sound_->command(now(), c.cmd, c.p0, c.p1);
    if (c.cmd == kSoundKeyOffAll) playing_ = false;  // the scene ended the song itself (fade out)
}

void GameAudio::song(int song) {
    if (!sound_) return;
    if (song > 0) {
        sound_->play_song(now(), song);
        playing_ = true;
    } else if (playing_) {
        sound_->command(now(), kSoundKeyOffAll);
        playing_ = false;
    } else {
        return;  // already silent (power on, or the scene switched off all voices itself)
    }
    log_line("Ton: Lied " + std::to_string(song));
}

void GameAudio::restart_song(int song) {
    if (!sound_) return;
    sound_->restart_song(now(), song);
    playing_ = true;
    log_line("Ton: Lied " + std::to_string(song) + " neu gestartet");
}

bool GameAudio::song_loading() const {
    return sound_ && sound_->song_loading(audio::frame_master(start_frame_) + audio::steps_master(hz_, steps_));
}

void GameAudio::step(bool hushed) {
    if (!sound_) return;
    const std::uint64_t until = audio::apu_cycle(now());
    sound_->run_until(until);
    sound_->take_samples(step_samples_, until);  // never more than up to the logic time
    delivered_ += step_samples_.size() / 2;
    if (!hushed) buffer_.push(step_samples_);
    ++steps_;
}

}  // namespace evermore::game

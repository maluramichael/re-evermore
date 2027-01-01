#include "game/game_audio.h"

#include <cmath>
#include <string>

#include "audio/title_sound.h"
#include "core/background.h"
#include "core/log_line.h"

namespace evermore::game {
namespace {

// Bis hierher reicht das Einschalten: Treiber und Lied 0 sind geladen (Einsprung 3 im Bild 377), Lied 1 folgt erst
// mit Bild 422. Nach dem Einsprung richtet sich der Treiber noch ein (Echopuffer): der Schnappschuss danach liegt
// deshalb erst bei Bild 386.
constexpr int kBootDoneFrame = 380;
// Bild, in dem das Einschalten beginnt (das erste Bild der Logo-Szene).
constexpr int kPowerOnFrame = 1;

// Letztes PAL-Bild, das beim Taktzählerstand cycle schon begonnen hat.
int frame_at(std::uint64_t cycle) {
    const auto mc = static_cast<std::uint64_t>(static_cast<double>(cycle) / audio::kClockRatio);
    return static_cast<int>((mc - audio::kVblankMaster) / audio::kMasterPerFrame) + 1;
}

// Puffer zur Ausgabe in Stereo-Samples. Anlaufen erst mit einem Logikschritt und einem Gerätepuffer (gemessen
// meist bis 20 ms, unter Last bis 40 ms), voll bei gut 100 ms: so viel kann der Ton höchstens hinter dem Bild liegen.
constexpr std::size_t kOutputPrime = 1280;
constexpr std::size_t kOutputCapacity = 3200;
// How far the device is filled ahead of what is heard, on top of the buffer above. Measured with DirectSound on
// Windows 11: at 48 ms it runs dry about 25 times a second, at 60 to 70 ms now and then under load, from 80 ms on
// never.
constexpr int kDeviceAheadMs = 80;

// Der Tonchip liefert je 64 halbe SPC700-Takte ein Sample.
constexpr double kCyclesPerSample = 64;

}  // namespace

// Samples je Sekunde bei hz Logikschritten: so schnell muss das Gerät abholen, damit der Puffer weder leer läuft noch
// überläuft. Bei 50 Hz etwas unter kSampleRate, weil ein Schritt ein PAL-Bild ist und nicht genau 20 ms.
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
    if (device && !demanded && background_mode()) return;  // Hintergrundmodus: kein Ton (HANDBUCH.md Abschnitt 18)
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
    if (c.cmd == kSoundKeyOffAll) playing_ = false;  // die Szene hat das Lied selbst beendet (Ausblenden)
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
        return;  // schon still (Einschalten, oder die Szene hat alle Stimmen selbst abgeschaltet)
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
    sound_->take_samples(step_samples_, until);  // nie mehr als bis zur Logikzeit
    delivered_ += step_samples_.size() / 2;
    if (!hushed) buffer_.push(step_samples_);
    ++steps_;
}

}  // namespace evermore::game

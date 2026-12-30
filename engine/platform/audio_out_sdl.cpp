// Tonausgabe auf macOS: ein dünner Adapter auf re::sdl::AudioOutput (anvil::sdl). Das Gerät zieht Stereo-Samples über
// den Rückruf aus der Quelle (im Spiel audio::SampleBuffer). Im Hintergrundmodus (und damit in allen Tests) wird nichts
// geöffnet: start() gibt false zurück, es ist nichts zu hören.
#include "core/background.h"
#include "core/log_line.h"
#include "platform/audio_out.h"
#include "re/sdl/audio_output.h"

namespace evermore {

AudioOut::AudioOut() = default;

AudioOut::~AudioOut() {
    stop();
}

bool AudioOut::start(const Source& source, int rate) {
    stop();
    if (background_mode()) return false;  // Hintergrundmodus: kein Ton
    out_ = std::make_unique<re::sdl::AudioOutput>(
        static_cast<std::uint32_t>(rate), [source](std::int16_t* lr, std::size_t frames) { source(lr, frames); },
        "EVERMORE_BACKGROUND");
    if (!out_->has_output()) {
        log_line("Ton: kein Audiogerät, keine Ausgabe");
        out_.reset();
        return false;
    }
    running_ = true;
    return true;
}

void AudioOut::stop() {
    out_.reset();
    running_ = false;
}

}  // namespace evermore

#include "game/game_audio.h"

#include <algorithm>
#include <string>

#include "core/background.h"
#include "core/log.h"

namespace evermore::game {

GameAudio::GameAudio(const std::vector<std::uint8_t>& rom) : rom_(rom) {
    if (background_mode()) return;  // Hintergrundmodus: kein Ton (HANDBUCH.md Abschnitt 18)
    audible_ = out_.start([this](std::int16_t* lr, std::size_t frames) { fill(lr, frames); }, audio::kSampleRate);
}

GameAudio::~GameAudio() {
    out_.stop();
}

void GameAudio::play(int song) {
    if (!audible_) return;
    std::unique_ptr<audio::Music> next;
    if (song > 0) {
        next = std::make_unique<audio::Music>(rom_);
        std::string err;
        if (!next->play(song, err)) {
            log_line("Ton: Lied " + std::to_string(song) + " nicht abspielbar: " + err);
            next.reset();
        }
    }
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        music_.swap(next);
    }
    // next hält jetzt das alte Lied und wird hier abgebaut, außerhalb der Sperre.
}

void GameAudio::fill(std::int16_t* lr, std::size_t frames) {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (music_) {
        music_->render(lr, frames);
    } else {
        std::fill(lr, lr + 2 * frames, std::int16_t{0});
    }
}

}  // namespace evermore::game

#include "game/game_audio.h"

#include <algorithm>
#include <string>

#include "core/background.h"
#include "core/log.h"

namespace evermore::game {

GameAudio::GameAudio(const std::vector<std::uint8_t>& rom) : music_(rom) {
    if (background_mode()) return;  // Hintergrundmodus: kein Ton (HANDBUCH.md Abschnitt 18)
    audible_ = out_.start([this](std::int16_t* lr, std::size_t frames) { fill(lr, frames); }, audio::kSampleRate);
}

GameAudio::~GameAudio() {
    out_.stop();
}

void GameAudio::play(int song) {
    if (!audible_) return;
    const std::lock_guard<std::mutex> lock(mutex_);
    playing_ = false;
    if (song <= 0) return;
    std::string err;
    playing_ = music_.play(song, err);
    if (!playing_) log_line("Ton: Lied " + std::to_string(song) + " nicht abspielbar: " + err);
}

void GameAudio::fill(std::int16_t* lr, std::size_t frames) {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (playing_) {
        music_.render(lr, frames);
    } else {
        std::fill(lr, lr + 2 * frames, std::int16_t{0});
    }
}

}  // namespace evermore::game

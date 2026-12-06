#include "game/game_audio.h"

#include <string>

#include "audio/title_sound.h"
#include "core/background.h"
#include "core/log.h"

namespace evermore::game {
namespace {

// Bis hierher reicht das Einschalten: Treiber und Lied 0 sind geladen (Einsprung 3 im Bild 377), Lied 1 folgt erst
// mit Bild 422. Erste Szenen mit kleinerer Bildnummer gelten als Einschalten.
constexpr int kBootDoneFrame = 380;
constexpr std::uint8_t kCmdKeyOffAll = 0x1A;

}  // namespace

GameAudio::GameAudio(const std::vector<std::uint8_t>& rom, bool device) {
    if (device && background_mode()) return;  // Hintergrundmodus: kein Ton (HANDBUCH.md Abschnitt 18)
    sound_ = std::make_unique<audio::Sound>(audio::extract_songs(rom));
    if (!device) return;
    audio::Sound* s = sound_.get();
    audible_ = out_.start([s](std::int16_t* lr, std::size_t frames) { s->render(lr, frames); }, audio::kSampleRate);
    if (!audible_) sound_.reset();
}

GameAudio::~GameAudio() {
    out_.stop();  // vor sound_: der Ausgabethread liest daraus
}

void GameAudio::start(int frame) {
    // Einschalten: Treiber und Lied 0 wie im Original; ab dem Titel schickt die Szene ihre Befehle selbst.
    audio::send_title_frames(*sound_, 0, kBootDoneFrame - 1);
    base_ = frame < kBootDoneFrame ? 0 : frame - kBootDoneFrame;
}

void GameAudio::send(int frame, std::uint8_t cmd, std::uint8_t p0, std::uint8_t p1) {
    if (!sound_) return;
    if (base_ < 0) start(frame);
    sound_->send(frame - base_, cmd, p0, p1);
    if (cmd == kCmdKeyOffAll) playing_ = false;  // die Szene hat das Lied selbst beendet (Ausblenden)
}

void GameAudio::frame(int frame) {
    if (!sound_) return;
    if (base_ < 0) start(frame);
    const int now = frame - base_;
    if (!pending_) return;
    const int song = *pending_;
    pending_.reset();
    if (song > 0) {
        sound_->play_song_at(now, song);
        playing_ = true;
    } else if (playing_) {
        sound_->send(now, kCmdKeyOffAll);
        playing_ = false;
    } else {
        return;  // schon still (Einschalten, oder die Szene hat alle Stimmen selbst abgeschaltet)
    }
    log_line("Ton: Lied " + std::to_string(song) + " ab Bild " + std::to_string(frame));
}

}  // namespace evermore::game

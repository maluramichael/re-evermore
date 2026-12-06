#pragma once
// Musik des Ablaufs: wechselt das Lied, wenn die Szene ein anderes verlangt (Scene::song), und gibt es über
// XAudio2 aus. Music ist nicht threadfest; AudioOut holt die Samples auf einem eigenen Thread. Ein neues Lied wird
// deshalb ohne Sperre in einem eigenen Music-Objekt aufgebaut, unter dem Mutex wird nur der Zeiger getauscht. Im
// Hintergrundmodus (und damit in allen Tests) bleibt alles stumm: es wird kein Gerät geöffnet und kein Lied aufgebaut.
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "audio/audio_out.h"
#include "audio/music.h"

namespace evermore::game {

class GameAudio {
public:
    // rom muss länger leben als GameAudio (Music liest daraus).
    explicit GameAudio(const std::vector<std::uint8_t>& rom);
    ~GameAudio();
    GameAudio(const GameAudio&) = delete;
    GameAudio& operator=(const GameAudio&) = delete;

    // Lied n starten, 0 = still.
    void play(int song);
    bool audible() const { return audible_; }

private:
    void fill(std::int16_t* lr, std::size_t frames);

    const std::vector<std::uint8_t>& rom_;
    std::mutex mutex_;
    std::unique_ptr<audio::Music> music_;  // nullptr = still
    bool audible_ = false;
    audio::AudioOut out_;  // zuletzt: wird zuerst zerstört und hält vorher den Ausgabethread an
};

}  // namespace evermore::game

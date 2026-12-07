#pragma once
// Tonausgabe über XAudio2 (Windows 10+): ein Thread hält drei Puffer zu je 512 Stereo-Samples in der Warteschlange
// und holt neue Samples von der Quelle (im Spiel audio::SampleBuffer). Im Hintergrundmodus (core/background.h) und
// damit in allen Tests wird kein Gerät geöffnet: start() gibt false zurück, es ist nichts zu hören. Fällt XAudio2 aus
// (Gerät weg, Fehler beim Einreihen), endet der Thread und running() wird false.
#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>

namespace evermore {

class AudioOut {
public:
    using Source = std::function<void(std::int16_t* lr, std::size_t frames)>;

    AudioOut() = default;
    ~AudioOut() { stop(); }
    AudioOut(const AudioOut&) = delete;
    AudioOut& operator=(const AudioOut&) = delete;

    // Startet die Ausgabe mit rate Hz. false im Hintergrundmodus oder ohne Audiogerät.
    bool start(const Source& source, int rate);
    void stop();
    bool running() const { return running_; }

private:
    void run(const Source& source, int rate);
    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> quit_{false};
};

}  // namespace evermore

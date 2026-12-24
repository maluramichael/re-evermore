#pragma once
// Tonausgabe über DirectSound (ab Windows XP, audio_out.cpp; macOS: anvil::sdl, audio_out_sdl.cpp): ein Thread hält
// einen Ring aus drei Blöcken zu je 512 Stereo-Samples gefüllt und holt neue Samples von der Quelle (im Spiel
// audio::SampleBuffer). Im Hintergrundmodus (core/background.h) und damit in allen Tests wird kein Gerät geöffnet:
// start() gibt false zurück, es ist nichts zu hören. Fällt DirectSound aus (Gerät weg, Fehler beim Schreiben), endet
// der Thread und running() wird false.
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <thread>

#ifndef _WIN32
namespace re {
namespace sdl {
class AudioOutput;
}  // namespace sdl
}  // namespace re
#endif

namespace evermore {

class AudioOut {
public:
    using Source = std::function<void(std::int16_t* lr, std::size_t frames)>;

    AudioOut();
    ~AudioOut();
    AudioOut(const AudioOut&) = delete;
    AudioOut& operator=(const AudioOut&) = delete;
    AudioOut(AudioOut&&) = delete;
    AudioOut& operator=(AudioOut&&) = delete;

    // Startet die Ausgabe mit rate Hz. false im Hintergrundmodus oder ohne Audiogerät.
    bool start(const Source& source, int rate);
    void stop();
    bool running() const { return running_; }

private:
#ifdef _WIN32
    void run(const Source& source, int rate);
    std::thread thread_;
    std::atomic<bool> quit_{false};
#else
    std::unique_ptr<re::sdl::AudioOutput> out_;
#endif
    std::atomic<bool> running_{false};
};

}  // namespace evermore

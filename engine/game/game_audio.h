#pragma once
// Ton des Ablaufs: der Nachbau des Soundtreibers (audio::Sound) über re::AudioOutput (anvil: DirectSound, sonst SDL2).
//
// Eine Zeitquelle, die Logik (HANDBUCH.md Abschnitt 28): Der Tonchip geht nur mit step() weiter, je Logikschritt um
// genau eine Taktlänge (audio::steps_master: bei 50 Hz ein PAL-Bild, bei 60 Hz ein Sechzigstel Sekunde), und was die
// Szene in einem Schritt schickt, gilt ab diesem Schritt. Eigene Bildnummern führt der Ton nicht, er zählt nur die
// Schritte seit dem letzten reset(). Pause, Menü und Laden machen keinen Schritt und sind deshalb still.
//
// reset() kennt zwei Stände, beide einmal beim Start vorbereitet und danach nur noch kopiert. Beim Einschalten (Ablauf
// am Anfang des Logos) lädt der Ton Treiber und Lied 0 im Lauf der ersten Bilder wie das Original (audio/title_sound
// bis Bild 379, bit-gleich geprüft). Nach einem Sprung mitten hinein ist das schon geschehen (Schnappschuss).
//
// Threads: Alle Methoden ruft der Logik-Thread; nur er fasst den Tonchip an. Der Ausgabethread liest ausschließlich
// aus dem begrenzten Puffer (audio/sample_buffer.h, selbst gesperrt).
//
// Im Hintergrundmodus (und damit in allen Tests) bleibt alles stumm: kein Gerät, keine Tondaten.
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

// Stereo-Samples je Sekunde bei hz Logikschritten (SampleBuffer, Ausgabegerät, Aufnahme).
int output_rate(int hz);

// The settings of the output device: silent in background mode.
re::AudioOutputOptions output_options();

class GameAudio final : public SoundSink {
public:
    // Holt die Tondaten einmal aus der ROM (audio::extract_songs); danach liest der Ton die ROM nicht mehr.
    // device = false (Tests): Ton ohne Ausgabegerät, auch im Hintergrundmodus, abzuholen über samples().
    // logic_hz: Logikschritte je Sekunde, wie der Ablauf sie rechnet (-hz).
    // demanded: den Tonchip auch im Hintergrundmodus vorbereiten (-showcase-sound); das Gerät bleibt dort trotzdem zu.
    explicit GameAudio(const std::vector<std::uint8_t>& rom, bool device = true, int logic_hz = kDefaultLogicHz,
                       bool demanded = false);
    ~GameAudio() override = default;
    GameAudio(const GameAudio&) = delete;
    GameAudio& operator=(const GameAudio&) = delete;

    // Neu gebaut steht der Ton wie nach reset(true).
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
    audio::Sound* sound() { return sound_.get(); }  // nullptr: stumm
    audio::SampleBuffer& samples() { return buffer_; }
    // Tonzeit seit reset(): Stereo-Samples, die die Schritte geliefert haben (auch die stummen im Zeitraffer).
    std::uint64_t delivered() const { return delivered_; }

private:
    // Master-Takt des laufenden Logikschritts: seine Kommandos gehen dann hinaus. Er liegt einen Schritt vor dem
    // Tonchip, damit sie pünktlich sind wie im Original.
    std::uint64_t now() const;

    const int hz_;
    std::unique_ptr<audio::Sound> power_on_;  // Stand beim Einschalten, wird nie gespielt
    std::unique_ptr<audio::Sound> loaded_;    // Schnappschuss nach dem Hochladen, wird nie weitergespielt
    std::unique_ptr<audio::Sound> sound_;     // nullptr: stumm
    audio::SampleBuffer buffer_;
    std::vector<std::int16_t> step_samples_;  // Samples eines Schritts auf dem Weg in den Puffer
    std::uint64_t steps_ = 0;                 // Logikschritte seit reset()
    int loaded_frame_ = 0;                    // PAL-Bild, bei dem loaded_ steht
    int start_frame_ = 0;                     // PAL-Bild, ab dem steps_ zählt
    std::uint64_t delivered_ = 0;             // Stereo-Samples seit reset()
    bool playing_ = false;                    // ein Lied läuft
    bool audible_ = false;
    std::optional<re::AudioOutput> out_;  // zuletzt: wird zuerst zerstört und hält vorher den Ausgabethread an
};

}  // namespace evermore::game

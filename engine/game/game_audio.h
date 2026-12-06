#pragma once
// Ton des Ablaufs: der Nachbau des Soundtreibers (audio::Sound) über XAudio2. Die Szenen melden über Game, welches
// Lied sie verlangen (Scene::song) und in welchem Bild sie stehen; daraus werden Kommandos zum Bild F.
//
// Beim Einschalten läuft der Ton des Originals vom Einschalten bis zum Titel Bild für Bild nach (audio/title_sound,
// bit-gleich geprüft), bis die Szene ein anderes Lied verlangt oder die Titelmusik ohne Eingabe ausliefe (Bild
// 2600). Jedes andere Lied startet wie im Spiel mit Sound::play_song_at (Hochladen geschätzt). Beginnt der Ablauf
// nicht beim Einschalten (-room, -start), lädt der Ton erst Treiber und Lied 0 und verschiebt die Bildnummern so,
// dass das Lied der ersten Szene gleich danach beginnt.
//
// Der Ton zählt Bilder mit 50 Hz (Master-Takt der PAL-SNES). Läuft die Logik mit 60 Hz, erreicht sie Bild F früher,
// als der Ton dort ist: Liedwechsel und Klänge kommen dann gegenüber dem Bild verzögert, im Tempo des Originals.
// Läuft die Logik dem Ton hinterher, gehen verspätete Kommandos sofort hinaus, verloren geht keins (Sound::command).
//
// Im Hintergrundmodus (und damit in allen Tests) bleibt alles stumm: kein Gerät, keine Tondaten.
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "audio/sound.h"
#include "platform/audio_out.h"

namespace evermore::game {

class GameAudio {
public:
    // Holt die Tondaten einmal aus der ROM (audio::extract_songs); danach liest der Ton die ROM nicht mehr.
    // device = false (Tests): Ton ohne Ausgabegerät, auch im Hintergrundmodus, abzuholen über sound().
    explicit GameAudio(const std::vector<std::uint8_t>& rom, bool device = true);
    ~GameAudio();
    GameAudio(const GameAudio&) = delete;
    GameAudio& operator=(const GameAudio&) = delete;

    // Die Szene verlangt Lied song (0 = still); wirksam mit dem nächsten frame().
    void play(int song) { pending_ = song; }
    // Die Szene steht in Bild frame (Bildnummer wie im Orakel).
    void frame(int frame);
    // Kommando einer Szene an den Treiber zum Bild frame (Klänge, Lautstärke); stumm: nichts.
    void send(int frame, std::uint8_t cmd, std::uint8_t p0, std::uint8_t p1);
    bool audible() const { return audible_; }
    audio::Sound* sound() { return sound_.get(); }

private:
    void start(int frame);

    std::unique_ptr<audio::Sound> sound_;  // nullptr: stumm
    std::optional<int> pending_;
    int base_ = -1;         // Tonbild = Szenenbild - base_ (-1: noch kein Bild gesehen)
    int title_next_ = -1;   // nächstes Tonbild des Titelskripts, -1: Titelskript aus
    bool playing_ = false;  // ein Lied läuft
    bool audible_ = false;
    AudioOut out_;  // zuletzt: wird zuerst zerstört und hält vorher den Ausgabethread an
};

}  // namespace evermore::game

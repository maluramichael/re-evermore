#pragma once
// Musik der Engine: setzt das Ton-RAM eines Liedes aus der ROM zusammen (audio/song_data), startet den Nachbau des
// Treibers (audio/driver) und schickt dieselben Kommandos wie das Spiel. Liefert Stereo-Samples mit 32040 Hz, der
// Ausgaberate des Tonchips (24,607 MHz / 768; Mesen2 und die meisten Konsolen, Sollwert 32000 Hz).
//
// Das Tempo kommt allein aus den Timern des Tonchips (Timer 0 und 1 auf 50 Hz, Timer 2 auf 2 kHz, eigener Quarz):
// unabhängig davon, ob die Spiellogik mit 50 Hz (Europa) oder 60 Hz (Engine, US) läuft.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "audio/apu.h"
#include "audio/driver.h"

namespace evermore::audio {

constexpr int kSampleRate = 32040;

class Music {
public:
    explicit Music(const std::vector<std::uint8_t>& rom) : rom_(rom) {}

    // Lied n starten wie das Spiel: Ton-RAM laden, Treiber-Einsprung, Kommando 02 (Echopuffer löschen),
    // 06 (Lied 0 der geladenen Daten starten), 28 $FF (Musiklautstärke). Abstände wie beim Titelbild (Europa):
    // 02 und 06 nach fester Zeit, jedes weitere Kommando erst, wenn der Treiber das vorige bestätigt hat
    // (Zähler auf Port 2 zurückgemeldet), wie es auch das Spiel abwartet.
    bool play(int song, std::string& err);

    // frames Stereo-Samples (L, R) erzeugen.
    void render(std::int16_t* lr, std::size_t frames);

    // Erste Originaladresse eines nicht nachgebauten Treiberpfades (0 = keiner).
    std::uint16_t unsupported_pc() const { return drv_ ? drv_->unsupported_pc() : 0; }

private:
    const std::vector<std::uint8_t>& rom_;
    std::unique_ptr<Apu> apu_;
    std::unique_ptr<Driver> drv_;
    std::size_t read_ = 0;
    struct Pending {
        std::uint64_t not_before;  // frühester Taktzählerstand
        bool wait_ack;             // erst nach Bestätigung des vorigen Kommandos
        std::uint8_t p0, p1, counter, cmd;
    };
    std::vector<Pending> queue_;
    std::uint8_t last_counter_ = 0;
    bool reported_ = false;  // nicht nachgebauter Pfad schon protokolliert
    void send_ready();
};

// 16-Bit-Stereo-WAV schreiben.
bool write_wav(const std::wstring& path, const std::vector<std::int16_t>& lr, int rate);

}  // namespace evermore::audio

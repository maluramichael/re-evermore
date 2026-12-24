#pragma once
// Begrenzter Puffer zwischen Spiellogik und Tonausgabe, die einzige Stelle, an der der Ton die Echtzeit berührt: die
// Logik legt je Schritt die Samples ihres Schritts hinein (game/game_audio.h), der Ausgabethread holt sie im Takt des
// Geräts ab. Leer: Stille, und erst ab prime Stereo-Samples wieder Ton, sonst knackt jede Schwankung der Logik. Voll:
// die ältesten fallen weg, der Rückstand bleibt begrenzt. Alle Methoden sind aus beiden Threads erlaubt; Daten und
// Füllzustand liegen hinter einer Sperre, capacity_ und prime_ sind fest.
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>
#include "core/span.h"

namespace evermore {
namespace audio {

class SampleBuffer {
public:
    // capacity und prime in Stereo-Samples (L, R).
    SampleBuffer(std::size_t capacity, std::size_t prime) : capacity_(capacity), prime_(prime) {}

    void push(evermore::span<const std::int16_t> lr);
    // Füllt frames Stereo-Samples; was fehlt, ist Stille.
    void pull(std::int16_t* lr, std::size_t frames);
    void clear();
    std::size_t size() const;  // Stereo-Samples

private:
    const std::size_t capacity_, prime_;
    mutable std::mutex mutex_;
    std::vector<std::int16_t> data_;  // L, R abwechselnd
    bool filling_ = true;             // wartet auf prime_ Samples
};

}  // namespace audio
}  // namespace evermore

#pragma once
//  Bounded buffer between game logic and audio output, the only point where sound touches real time: the
//  logic deposits the samples of its current step into it each step (game/game_audio.h); the output thread fetches them
//  at the clock rate of the device. Empty: silence, and only once prime stereo samples are present does sound resume,
//  otherwise every fluctuation in the logic causes a crackle. Full: the oldest are dropped, and the backlog stays
//  bounded. All methods are callable from both threads; data and fill state are guarded by a lock; capacity_ and prime_
//  are fixed.
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>
#include "core/span.h"

namespace evermore::audio {

class SampleBuffer {
public:
    //  capacity and prime in stereo samples (L, R).
    SampleBuffer(std::size_t capacity, std::size_t prime) : capacity_(capacity), prime_(prime) {}

    void push(evermore::span<const std::int16_t> lr);
    //  Fills frames stereo samples; anything short is silence.
    void pull(std::int16_t* lr, std::size_t frames);
    void clear();
    std::size_t size() const;  // Stereo-Samples

private:
    const std::size_t capacity_, prime_;
    mutable std::mutex mutex_;
    std::vector<std::int16_t> data_;  // L, R abwechselnd
    bool filling_ = true;             // waits for prime_ Samples
};

}  // namespace evermore::audio

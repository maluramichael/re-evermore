#pragma once
// Replaying saved inputs in portions: loading a slot from a file (game/devstate.h) runs over several passes of
// the main loop, each with a time budget, so the window never hangs. The caller decides when a portion ends
// (stop); the result is the same as in one go, because every step processes exactly one input in the same order.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace evermore::game {

class Replay {
public:
    explicit Replay(std::vector<std::uint16_t> inputs) : inputs_(std::move(inputs)) {}

    // Plays on until everything is replayed or stop() returns true. stop is asked after every step, so every call
    // makes at least one step. true if everything is replayed afterwards.
    bool advance(const std::function<void(std::uint16_t)>& step, const std::function<bool()>& stop);
    bool done() const { return next_ >= inputs_.size(); }
    std::size_t position() const { return next_; }
    std::size_t size() const { return inputs_.size(); }
    // 0 to 100; 100 only once everything is replayed.
    int percent() const;

private:
    std::vector<std::uint16_t> inputs_;
    std::size_t next_ = 0;
};

}  // namespace evermore::game

#include "game/replay.h"

namespace evermore::game {

bool Replay::advance(const std::function<void(std::uint16_t)>& step, const std::function<bool()>& stop) {
    // Bounded by the number of inputs: every pass moves next_ on by one.
    while (next_ < inputs_.size()) {
        step(inputs_[next_]);
        ++next_;
        if (stop && stop()) break;
    }
    return done();
}

int Replay::percent() const {
    if (done()) return 100;
    // Rounded down to whole percent and at most 99: 100 means done.
    const auto p = static_cast<int>(next_ * 100 / inputs_.size());
    return p > 99 ? 99 : p;
}

}  // namespace evermore::game

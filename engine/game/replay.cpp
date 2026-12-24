#include "game/replay.h"

namespace evermore {
namespace game {

bool Replay::advance(const std::function<void(std::uint16_t)>& step, const std::function<bool()>& stop) {
    // Begrenzt durch die Zahl der Eingaben: jeder Durchlauf rückt next_ um eins vor.
    while (next_ < inputs_.size()) {
        step(inputs_[next_]);
        ++next_;
        if (stop && stop()) break;
    }
    return done();
}

int Replay::percent() const {
    if (done()) return 100;
    // Auf ganze Prozent abgerundet und höchstens 99: 100 heißt fertig.
    const auto p = static_cast<int>(next_ * 100 / inputs_.size());
    return p > 99 ? 99 : p;
}

}  // namespace game
}  // namespace evermore

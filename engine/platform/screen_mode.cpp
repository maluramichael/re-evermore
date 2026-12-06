#include "platform/screen_mode.h"

#include <cstddef>
#include <cstdlib>

namespace evermore {

int choose_screen_mode(const std::vector<ScreenMode>& modes, int w, int h) {
    int best = -1;
    long long best_diff = 0;
    for (std::size_t i = 0; i < modes.size(); ++i) {
        const ScreenMode& m = modes[i];
        const long long diff = std::llabs(static_cast<long long>(m.w) * m.h - static_cast<long long>(w) * h) +
                               std::llabs(static_cast<long long>(m.w - w)) +
                               std::llabs(static_cast<long long>(m.h - h));
        if (best < 0 || diff < best_diff ||
            (diff == best_diff && m.refresh > modes[static_cast<std::size_t>(best)].refresh)) {
            best = static_cast<int>(i);
            best_diff = diff;
        }
    }
    return best;
}

}  // namespace evermore

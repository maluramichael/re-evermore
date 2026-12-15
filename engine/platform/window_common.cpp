#include <algorithm>

#include "platform/window.h"

namespace evermore {

int fitting_scale(int work_w, int work_h, int frame_w, int frame_h, int virt_w, int virt_h) {
    if (virt_w <= 0 || virt_h <= 0) return 1;
    const int kw = (work_w - frame_w) / virt_w;
    const int kh = (work_h - frame_h) / virt_h;
    return std::max(1, std::min(kw, kh));
}

ShowPlan show_plan(bool visible, bool background, bool spectator) {
    if (!visible) return ShowPlan::Hidden;
    if (spectator) return ShowPlan::TopNoActivate;
    return background ? ShowPlan::BottomNoActivate : ShowPlan::Normal;
}

}  // namespace evermore

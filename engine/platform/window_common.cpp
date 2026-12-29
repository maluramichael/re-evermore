#include <algorithm>

#include "platform/window.h"

namespace evermore {

ShowPlan show_plan(bool visible, bool background, bool spectator) {
    if (!visible) return ShowPlan::Hidden;
    if (spectator) return ShowPlan::TopNoActivate;
    return background ? ShowPlan::BottomNoActivate : ShowPlan::Normal;
}

int Window::wide_width() const {
    const Size cs = client_size();
    if (cs.w <= 0 || cs.h <= 0) return kSnesWidth;
    const float s = display_scale(cs.w, cs.h, kSnesWidth, kSnesHeight, options_.integer_scale, options_.allow_crop);
    return s > 0 ? std::max(kSnesWidth, static_cast<int>(static_cast<float>(cs.w) / s)) : kSnesWidth;
}

void Window::set_border(BorderMode border) {
    options_.border = border;
    redraw();
}

void Window::set_integer_scale(bool on) {
    options_.integer_scale = on;
    redraw();
}

void Window::present(const Image& image, const Image* overlay) {
    image_ = image;
    overlay_ = overlay ? *overlay : Image();
    performance_.frame();
    redraw();
}

}  // namespace evermore

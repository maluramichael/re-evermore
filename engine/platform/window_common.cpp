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
    redraw();
}

}  // namespace evermore

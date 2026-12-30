#include "platform/window.h"

namespace evermore {

int Window::wide_width() const {
    const Size cs = client_size();
    return wide_picture_width(cs.w, cs.h, options_.integer_scale, options_.allow_crop);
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

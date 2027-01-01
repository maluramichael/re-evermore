#include "platform/window.h"

#include "core/background.h"

namespace evermore {

bool Window::window_size_allowed() const {
    return options_.visible && !options_.test_modes && !options_.spectator && !options_.bounds && !background_mode();
}

re::WindowSize Window::window_size() const {
    return window_size_allowed() ? options_.window_size : re::WindowSize{};
}

bool Window::set_window_size(re::WindowSize size) {
    if (!window_size_allowed()) return false;
    window_size_rejected_ = !window_->set_window_size(size);
    if (window_size_rejected_) return false;
    options_.window_size = size;
    if (!size.automatic()) zoom_resize_pending_ = false;
    redraw();
    return true;
}

bool Window::window_size_unavailable() const {
    return window_size_rejected_ || window_->window_size_unavailable();
}

bool Window::take_window_size_reset() {
    if (!window_->take_window_size_reset()) return false;
    options_.window_size = {};
    window_size_rejected_ = false;
    return true;
}

int Window::wide_width() const {
    return wide_picture_width(client_size(), options_.integer_scale, options_.allow_crop, options_.zoom);
}

void Window::set_border(BorderMode border) {
    options_.border = border;
    redraw();
}

void Window::set_integer_scale(bool on) {
    options_.integer_scale = on;
    redraw();
}

void Window::resize_for_zoom() {
    if (!zoom_resize_pending_ || mode_ != DisplayMode::Window) return;
    // Apply once so a manual resize survives frame updates and fullscreen round trips.
    zoom_resize_pending_ = false;
    window_->set_client_size(kSnesWidth * options_.zoom, kSnesHeight * options_.zoom);
}

void Window::set_picture_zoom(int zoom, bool widescreen) {
    options_.zoom = zoom;
    zoom_resize_pending_ = zoom > 0 && !widescreen;
    if (zoom_resize_pending_ && !window_size().automatic()) set_window_size({});
    resize_for_zoom();
    redraw();
}

void Window::present(const Image& image, const Image* overlay) {
    image_ = image;
    overlay_ = overlay ? *overlay : Image();
    performance_.frame();
    redraw();
}

}  // namespace evermore

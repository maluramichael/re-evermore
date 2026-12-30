// The game's window on Windows: a thin adapter on re::win32::Window (anvil::win32: window, background mode, full
// screen, keys). Here is what only this game needs: the presenter (Direct3D 9 or GDI), the key state the game reads and
// posted keys.
#include "platform/window.h"

#include <exception>

#include "core/background.h"
#include "core/log_line.h"
#include "core/utf8.h"
#include "platform/presenter.h"

namespace evermore {
namespace {

re::WindowMode anvil_mode(DisplayMode m) {
    if (m == DisplayMode::Window) return re::WindowMode::Windowed;
    return m == DisplayMode::Exclusive ? re::WindowMode::Exclusive : re::WindowMode::Borderless;
}

Size start_size(const WindowOptions& options) {
    if (options.client_w > 0 && options.client_h > 0) return {options.client_w, options.client_h};
    const int k = re::Window::fitting_scale(kSnesWidth, kSnesHeight, kBackgroundEnv);
    return {kSnesWidth * k, kSnesHeight * k};
}

// Outer rectangle of a spectator window without one of its own: where a normal window would open.
re::Rect start_place(Size size) {
    re::WindowOptions hidden;
    hidden.visible = false;
    return re::Window("", size.w, size.h, hidden).planned_rect();
}

}  // namespace

Window::Window(const WindowOptions& options) : options_(options) {
    const Size size = start_size(options);
    re::Rect tile;
    if (options.bounds) {
        const Rect& b = *options.bounds;
        tile = {b.x, b.y, b.x + b.w, b.y + b.h};
    } else if (options.spectator) {
        tile = start_place(size);
    }
    re::WindowOptions o;
    o.tile = options.bounds || options.spectator ? &tile : nullptr;
    // Somebody watches a spectator window: background mode does not send it off the screen (no variable has this name).
    o.background_env = options.spectator ? "" : kBackgroundEnv;
    o.visible = options.visible;
    // pump() switches: Direct3D has to leave its exclusive full screen before the window gets its frame back.
    o.alt_enter_switches = false;
    o.renderer_exclusive = true;
    o.events = true;
    o.oversize = true;  // 4K recordings on a smaller monitor
    window_ = std::make_unique<re::Window>(narrow(options.title), size.w, size.h, o);
    window_->set_escape_closes(false);  // Esc opens the menu
    if (options.start_mode != DisplayMode::Window) set_mode(options.start_mode);
}

Window::~Window() = default;

HWND Window::hwnd() const {
    return window_->handle();
}

void Window::close() {
    closed_ = true;
}

std::string Window::renderer() const {
    return presenter_ ? presenter_->name() : "none";
}

bool Window::modes_allowed() const {
    if (options_.spectator) return false;
    return !background_mode() || (options_.test_modes && !options_.visible);
}

void Window::set_mode(DisplayMode mode) {
    if (mode == mode_ || !modes_allowed()) return;
    // Exclusive needs the device; a test plays it through as borderless.
    if (mode == DisplayMode::Exclusive && (background_mode() || !presenter_)) mode = DisplayMode::Borderless;
    if (mode_ == DisplayMode::Exclusive) presenter_->set_exclusive(false);
    window_->set_mode(anvil_mode(mode));
    if (mode == DisplayMode::Exclusive) presenter_->set_exclusive(true);
    mode_ = mode;
    redraw();
}

Size Window::client_size() const {
    return {window_->width(), window_->height()};
}

void Window::create_presenter() {
    try {
        presenter_ = make_presenter(options_.renderer, hwnd());
    } catch (const std::exception& e) {
        log_line(std::string("Anzeige: GDI, weil ") + e.what());
        presenter_ = make_presenter("gdi", hwnd());
    }
    presenter_->set_vsync(!options_.spectator);
    presenter_->set_performance(&performance_);
    log_line("Anzeige: " + presenter_->describe());
}

void Window::redraw() {
    if (image_.width <= 0 || window_->minimized()) return;
    const auto [w, h] = client_size();
    if (w <= 0 || h <= 0) return;  // a tile smaller than its frame
    const float s = display_scale(w, h, image_.width, image_.height, options_.integer_scale, options_.allow_crop);
    rect_ = display_rect(w, h, image_.width, image_.height, s);
    if (!presenter_) {
        create_presenter();
        window_->set_paint([this] { redraw(); });  // before the first picture the window is black
    }
    const Image* const overlay = overlay_.width > 0 ? &overlay_ : nullptr;
    if (presenter_->draw(image_, w, h, rect_, options_.border, overlay) || !presenter_->lost()) return;
    log_line("Anzeige: Gerät verloren, lege es neu an");
    presenter_.reset();
    create_presenter();
    if (mode_ == DisplayMode::Exclusive && !presenter_->set_exclusive(true)) mode_ = DisplayMode::Borderless;
    presenter_->draw(image_, w, h, rect_, options_.border, overlay);
}

bool Window::read_back(Image& out) {
    return presenter_ && presenter_->read_back(out);
}

bool Window::key_down(int vk) const {
    return vk >= 0 && vk < 256 && keys_[static_cast<std::size_t>(vk)];
}

void Window::take_keys() {
    using Type = re::WindowEvent::Type;
    for (const re::WindowEvent& e : window_->take_events()) {
        if (e.type == Type::KeyDown || e.type == Type::KeyUp)
            keys_[static_cast<std::size_t>(e.key)] = e.type == Type::KeyDown;
        else if (e.type == Type::FocusLost)
            keys_.fill(false);
    }
}

void Window::post_key(int vk, bool down) {
    // lParam as from the keyboard: bit 30 the state before, bit 31 let go.
    const std::intptr_t lparam = down ? 1 : static_cast<std::intptr_t>(0xC0000001u);
    const bool system = vk == VK_F10;  // the keyboard sends F10 as a system key
    const UINT message = down ? (system ? WM_SYSKEYDOWN : WM_KEYDOWN) : (system ? WM_SYSKEYUP : WM_KEYUP);
    window_->handle_message(message, static_cast<std::uintptr_t>(vk), lparam);
    take_keys();
}

bool Window::pump() {
    if (!window_->pump_messages()) closed_ = true;
    take_keys();
    while (window_->take_alt_enter()) {
        if (!modes_allowed()) continue;
        set_mode(mode_ == DisplayMode::Window ? options_.fullscreen : DisplayMode::Window);
        ++toggles_;
    }
    return !closed_;
}

}  // namespace evermore

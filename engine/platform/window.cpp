// The game's window on Windows: a thin adapter on re::win32::Window (anvil::win32: window, background mode, full
// screen, keys) and re::win32::D3d9Presenter. Here is what only this game needs: which of the two shows the picture,
// the key state the game reads and posted keys.
#include "platform/window.h"

#include "core/background.h"
#include "core/log_line.h"
#include "core/utf8.h"
#include "re/win32/present_d3d9.h"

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

Size monitor_size(HWND window) {
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info);
    const RECT& r = info.rcMonitor;
    return {static_cast<int>(r.right - r.left), static_cast<int>(r.bottom - r.top)};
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
    o.explicit_size = options.client_w > 0 && options.client_h > 0;
    if (!options.spectator && !options.test_modes) o.placement_file = options.placement_file.c_str();
    o.alt_enter_switches = false;  // pump() switches
    o.events = true;
    o.oversize = true;  // 4K recordings on a smaller monitor
    o.window_size = window_size();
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
    if (shown_.width <= 0) return "none";
    return d3d9_ ? "Direct3D 9" : "GDI";
}

bool Window::modes_allowed() const {
    if (options_.spectator) return false;
    return !background_mode() || (options_.test_modes && !options_.visible);
}

void Window::set_mode(DisplayMode mode) {
    if (mode == mode_ || !modes_allowed()) return;
    if (mode == DisplayMode::Exclusive && background_mode()) mode = DisplayMode::Borderless;  // a test plays it through
    if (mode == DisplayMode::Exclusive) {
        // The picture is scaled to the desktop, the monitor does not switch its resolution.
        const Size desktop = monitor_size(hwnd());
        window_->set_exclusive_size(desktop.w, desktop.h);
    }
    window_->set_mode(anvil_mode(mode));
    mode_ = mode;
    redraw();
}

Size Window::client_size() const {
    return {window_->width(), window_->height()};
}

void Window::open_renderer() {
    if (options_.renderer != "gdi") {
        re::win32::D3d9PresentOptions o;
        o.vsync = !options_.spectator && !background_mode();
        d3d9_ = std::make_unique<re::win32::D3d9Presenter>(hwnd(), o);  // logs the graphics card or why there is none
        if (!d3d9_->ok()) d3d9_.reset();
    }
    if (!d3d9_) log_line("Picture: GDI");
    window_->set_paint([this] { redraw(); });  // before the first picture the window is black
}

// Direct3D 9 shows nothing while its device is lost and goes on by itself. After an error that waiting does not cure,
// GDI takes over.
void Window::show(const Image& picture) {
    if (d3d9_) {
        if (d3d9_->present(picture.pixels.data(), picture.width, picture.height) || d3d9_->ok()) return;
        d3d9_.reset();
        log_line("Picture: GDI");
    }
    window_->present(picture.pixels.data(), picture.width, picture.height);
}

void Window::redraw() {
    if (image_.width <= 0 || window_->minimized()) return;
    const auto [w, h] = client_size();
    if (w <= 0 || h <= 0) return;  // a tile smaller than its frame
    const float s = display_scale(w, h, image_.width, image_.height, options_.integer_scale, options_.allow_crop);
    rect_ = display_rect(w, h, image_.width, image_.height, s);
    if (shown_.width <= 0) open_renderer();
    // Made in software (display.h), so that Direct3D 9, GDI and the tests show the same pixels.
    shown_ = compose(image_, w, h, rect_, options_.border, overlay_.width > 0 ? &overlay_ : nullptr);
    draw_performance(shown_, &performance_);
    show(shown_);
}

bool Window::read_back(Image& out) {
    if (!d3d9_) {
        if (shown_.width <= 0) return false;
        out = shown_;
        return true;
    }
    int w = 0, h = 0;
    std::vector<std::uint32_t> pixels;
    if (!d3d9_->read_back(&pixels, &w, &h)) return false;
    out = Image(w, h);
    out.pixels = std::move(pixels);
    return true;
}

bool Window::key_down(int vk) const {
    return vk >= 0 && vk < 256 && keys_[static_cast<std::size_t>(vk)];
}

void Window::set_unfocused_input(bool enabled) {
    unfocused_input_ = enabled && options_.visible && !options_.spectator && !background_mode();
    window_->set_unfocused_input(unfocused_input_);
}

bool Window::unfocused_key_down(int vk, int menu_key) const {
    return unfocused_input_ && GetForegroundWindow() != hwnd() &&
           window_->gameplay_key_down(vk, {menu_key, VK_F5, VK_F9});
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

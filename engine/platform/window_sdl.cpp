// Das Fenster der Engine auf macOS: ein dünner Adapter auf re::sdl::Window (anvil::sdl: SDL2, Tasten,
// Alt/Option/Cmd+Enter, Hintergrundmodus). Skalieren, Ränder und das Menü darüber rechnet die Engine selbst
// (platform/display.h, compose), wie unter Windows; anvil bekommt ein fertiges Bild in Fenstergröße
// und zeigt es 1:1. So gelten dieselben Regeln für Faktor, Ränder und Breitbild wie unter Windows (HANDBUCH.md
// Abschnitte 4 bis 7).
#include "core/background.h"
#include "core/log_line.h"
#include "core/utf8.h"
#include "platform/window.h"

namespace evermore {
namespace {

re::WindowMode anvil_mode(DisplayMode m) {
    return m == DisplayMode::Window ? re::WindowMode::Windowed : re::WindowMode::Borderless;
}
}  // namespace

Window::Window(const WindowOptions& options) : options_(options) {
    int cw = options.client_w, ch = options.client_h;
    if (cw <= 0 || ch <= 0) {
        const int k = re::Window::fitting_scale(kSnesWidth, kSnesHeight, kBackgroundEnv);
        cw = kSnesWidth * k;
        ch = kSnesHeight * k;
    }
    std::optional<re::Rect> tile;
    if (options.bounds)
        tile = re::Rect{options.bounds->x, options.bounds->y, options.bounds->x + options.bounds->w,
                        options.bounds->y + options.bounds->h};
    re::WindowOptions o;
    o.tile = tile ? &*tile : nullptr;
    o.background_env = kBackgroundEnv;
    o.visible = options.visible;
    o.explicit_size = options.client_w > 0 && options.client_h > 0;
    if (!options.spectator && !options.test_modes) o.placement_file = options.placement_file.c_str();
    o.window_size = window_size();
    window_ = std::make_unique<re::Window>(narrow(options.title), cw, ch, o);
    constexpr bool kEscapeClosesWindow = false;          // Esc öffnet das Menü der Entwicklerplätze, es beendet nichts
    constexpr bool kIntegerScale = true, kBlur = false;  // fertiges Bild 1:1, das Skalieren macht compose
    window_->set_escape_closes(kEscapeClosesWindow);
    window_->set_presentation(kIntegerScale, kBlur);
    if (window_size().automatic()) set_picture_zoom(options.zoom, options.widescreen);
    if (options.start_mode != DisplayMode::Window) set_mode(options.start_mode);
}

Window::~Window() = default;

HWND Window::hwnd() const {
    return window_->native_handle();
}

void Window::close() {
    closed_ = true;
}

std::string Window::renderer() const {
    return "SDL2";
}

bool Window::modes_allowed() const {
    // Im Hintergrundmodus nie Vollbild (Abschnitt 18); unsichtbare Testfenster dürfen es durchspielen (anvil merkt es
    // sich dann nur).
    if (options_.spectator) return false;
    return !background_mode() || (options_.test_modes && !options_.visible);
}

void Window::set_mode(DisplayMode mode) {
    if (mode == mode_ || !modes_allowed()) return;
    // Exklusiv gibt es hier nicht (kein Wechsel des Bildschirmmodus): es wird randlos.
    window_->set_mode(anvil_mode(mode));
    mode_ = mode == DisplayMode::Exclusive ? DisplayMode::Borderless : mode;
    resize_for_zoom();
    redraw();
}

Size Window::client_size() const {
    return {window_->width(), window_->height()};
}

void Window::redraw() {
    if (image_.width <= 0) return;
    const int cw = window_->width(), ch = window_->height();
    if (cw <= 0 || ch <= 0) return;  // minimiert: nichts zu zeichnen
    const float s = display_scale(cw, ch, image_.width, image_.height, options_.integer_scale, options_.allow_crop, 0,
                                  options_.zoom);
    rect_ = display_rect(cw, ch, image_.width, image_.height, s);
    shown_ = compose(image_, cw, ch, rect_, options_.border, overlay_.width > 0 ? &overlay_ : nullptr);
    draw_performance(shown_, &performance_);
    window_->present(shown_.pixels.data(), shown_.width, shown_.height);
}

bool Window::read_back(Image& out) {
    if (shown_.width <= 0) return false;
    out = shown_;
    return true;
}

bool Window::pump() {
    const int w = window_->width(), h = window_->height();
    const bool open = window_->pump_messages();
    if (!open) closed_ = true;
    if (window_->take_mode_changed()) {  // Alt+Enter (Option, Cmd) in anvil
        mode_ = window_->mode() == re::WindowMode::Windowed ? DisplayMode::Window : DisplayMode::Borderless;
        resize_for_zoom();
        ++toggles_;
    }
    if (open && (window_->width() != w || window_->height() != h)) redraw();  // Größe oder Modus geändert
    return open && !closed_;
}

re::GamepadState Window::read_gamepad() const {
    if (!gamepads_) {
        gamepads_.emplace();
        window_->set_event_hook([this](const void* event) {
            gamepads_->handle_event(event);
            return false;
        });
    }
    return gamepads_->read(0);
}

bool Window::key_down(int vk) const {
    return vk >= 0 && vk < 256 && (keys_[static_cast<std::size_t>(vk)] || window_->key_down(vk));
}

void Window::post_key(int vk, bool down) {
    if (vk >= 0 && vk < 256) keys_[static_cast<std::size_t>(vk)] = down;
}

}  // namespace evermore

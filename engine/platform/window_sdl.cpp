// Das Fenster der Engine auf macOS: ein dünner Adapter auf re::sdl::Window (anvil::sdl: SDL2, Tasten,
// Alt/Option/Cmd+Enter, Hintergrundmodus). Skalieren, Ränder und das Menü darüber rechnet die Engine selbst
// (platform/display.h, compose), wie der GDI-Presenter unter Windows; anvil bekommt ein fertiges Bild in Fenstergröße
// und zeigt es 1:1. So gelten dieselben Regeln für Faktor, Ränder und Breitbild wie unter Windows (HANDBUCH.md
// Abschnitte 4 bis 7).
#include <SDL.h>

#include <algorithm>

#include "core/background.h"
#include "core/log.h"
#include "core/utf8.h"
#include "platform/window.h"
#include "re/sdl/window.h"

namespace evermore {
namespace {
constexpr const char* kBackgroundEnv = "EVERMORE_BACKGROUND";

re::WindowMode sdl_mode(DisplayMode m) {
    return m == DisplayMode::Window ? re::WindowMode::Windowed : re::WindowMode::Borderless;
}
}  // namespace

Window::Window(const WindowOptions& options) : options_(options) {
    int cw = options.client_w, ch = options.client_h;
    if (cw <= 0 || ch <= 0) {
        const int k = re::sdl::Window::fitting_scale(kSnesWidth, kSnesHeight, kBackgroundEnv);
        cw = kSnesWidth * k;
        ch = kSnesHeight * k;
    }
    std::optional<re::Rect> tile;
    if (options.bounds)
        tile = re::Rect{options.bounds->x, options.bounds->y, options.bounds->x + options.bounds->w,
                        options.bounds->y + options.bounds->h};
    sdl_ = std::make_unique<re::sdl::Window>(narrow(options.title), cw, ch, tile ? &*tile : nullptr, kBackgroundEnv);
    sdl_->set_escape_closes(false);  // Esc öffnet das Menü der Entwicklerplätze, es beendet nichts
    sdl_->set_presentation(true, false);
    plan_ = show_plan(options.visible, background_mode(), options.spectator);
    if (plan_ == ShowPlan::Hidden && !background_mode())
        SDL_HideWindow(static_cast<SDL_Window*>(sdl_->native_handle()));
    if (options.start_mode != DisplayMode::Window) set_mode(options.start_mode);
}

Window::~Window() = default;

HWND Window::hwnd() const {
    return sdl_->native_handle();
}

void Window::close() {
    closed_ = true;
}

std::string Window::renderer() const {
    return "SDL2 (anvil)";
}

bool Window::modes_allowed() const {
    // Im Hintergrundmodus nie Vollbild (Abschnitt 18); unsichtbare Testfenster dürfen es durchspielen (anvil merkt es
    // sich dann nur).
    if (options_.spectator) return false;
    return !background_mode() || (options_.test_modes && plan_ == ShowPlan::Hidden);
}

void Window::set_mode(DisplayMode mode) {
    if (mode == mode_ || !modes_allowed()) return;
    // Exklusiv gibt es hier nicht (kein Wechsel des Bildschirmmodus): es wird randlos.
    sdl_->set_mode(sdl_mode(mode));
    mode_ = mode == DisplayMode::Exclusive ? DisplayMode::Borderless : mode;
    redraw();
}

Size Window::client_size() const {
    return {sdl_->width(), sdl_->height()};
}

int Window::wide_width() const {
    const int cw = sdl_->width(), ch = sdl_->height();
    if (cw <= 0 || ch <= 0) return kSnesWidth;
    const float s = display_scale(cw, ch, kSnesWidth, kSnesHeight, options_.integer_scale, options_.allow_crop);
    return s > 0 ? std::max(kSnesWidth, static_cast<int>(static_cast<float>(cw) / s)) : kSnesWidth;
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

void Window::redraw() {
    if (image_.width <= 0) return;
    const int cw = sdl_->width(), ch = sdl_->height();
    if (cw <= 0 || ch <= 0) return;  // minimiert: nichts zu zeichnen
    const float s = display_scale(cw, ch, image_.width, image_.height, options_.integer_scale, options_.allow_crop);
    rect_ = display_rect(cw, ch, image_.width, image_.height, s);
    last_ = compose(image_, cw, ch, rect_, options_.border, overlay_.width > 0 ? &overlay_ : nullptr);
    sdl_->present(last_.pixels.data(), last_.width, last_.height);
}

bool Window::read_back(Image& out) {
    if (last_.width <= 0) return false;
    out = last_;
    return true;
}

bool Window::pump() {
    const int w = sdl_->width(), h = sdl_->height();
    const bool open = sdl_->pump_messages();
    if (!open) closed_ = true;
    if (sdl_->take_mode_changed()) {  // Alt+Enter (Option, Cmd) in anvil
        mode_ = sdl_->mode() == re::WindowMode::Windowed ? DisplayMode::Window : DisplayMode::Borderless;
        ++toggles_;
    }
    if (open && (sdl_->width() != w || sdl_->height() != h)) redraw();  // Größe oder Modus geändert
    return open && !closed_;
}

bool Window::key_down(int vk) const {
    return vk >= 0 && vk < 256 && (keys_[static_cast<std::size_t>(vk)] || sdl_->key_down(vk));
}

void Window::post_key(int vk, bool down) {
    if (vk >= 0 && vk < 256) keys_[static_cast<std::size_t>(vk)] = down;
}

}  // namespace evermore

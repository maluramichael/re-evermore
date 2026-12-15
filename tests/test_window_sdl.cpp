// Fenster auf macOS (SDL über anvil::sdl, platform/window_sdl.cpp): unsichtbares Testfenster, Bildausgabe und Tasten.
// Das Gegenstück zu den Win32-Fenstertests in test_window.cpp (Fensternachrichten, Taskleiste), die dort nur unter
// Windows laufen.
#include <algorithm>
#include <string>

#include "check.h"
#include "gfx/image.h"
#include "os_compat.h"
#include "platform/screen_mode.h"
#include "platform/window.h"

using namespace evermore;
using evermore::test::check;

namespace {

Image gradient_frame() {
    Image img(256, 224);
    for (int y = 0; y < img.height; ++y)
        for (int x = 0; x < img.width; ++x)
            img.at(x, y) = 0xFF000000u | static_cast<std::uint32_t>(x << 16) | static_cast<std::uint32_t>(y << 8) | 0x40u;
    return img;
}

}  // namespace

EVERMORE_TEST(window_sdl_present_offscreen) {
    WindowOptions o;
    o.visible = false;
    o.client_w = 1280;
    o.client_h = 720;
    o.border = BorderMode::Black;
    Window w(o);
    check(w.pump(), "Fenster lebt");
    const Image frame = gradient_frame();
    w.present(frame);
    Image got;
    check(w.read_back(got), "Fensterbild ausgelesen");
    // Die Zeichenfläche hat echte Pixel: auf Retina doppelt so viele wie die Punkte der Fenstergröße.
    const Size cs = w.client_size();
    const Rect r = w.image_rect();
    const int k = std::min(cs.w / frame.width, cs.h / frame.height);
    check(k >= 3 && r.w == frame.width * k && r.h == frame.height * k && r.x == (cs.w - r.w) / 2 &&
              r.y == (cs.h - r.h) / 2,
          "ganzzahlig vergrößert und in der Mitte (Faktor " + std::to_string(k) + ")");
    check(got.width == cs.w && got.height == cs.h && got.at(r.x + k * 10, r.y + k * 20) == frame.at(10, 20) &&
              got.at(r.x - 1, cs.h / 2) == 0xFF000000u,
          "Pixelprobe im Bild und schwarzer Rand");
    check(!IsWindowVisible(w.hwnd()), "Testfenster bleibt unsichtbar");
}

EVERMORE_TEST(window_sdl_keys_posted_are_seen_and_released) {
    WindowOptions o;
    o.visible = false;
    o.client_w = 512;
    o.client_h = 448;
    Window w(o);
    check(!w.key_down(VK_RETURN) && !w.key_down(VK_F10), "zuerst keine Taste unten");
    w.post_key(VK_RETURN, true);
    w.post_key(VK_F10, true);
    check(w.key_down(VK_RETURN) && w.key_down(VK_F10) && !w.key_down(VK_ESCAPE), "gedrückte Tasten sind unten");
    w.pump();
    check(w.key_down(VK_RETURN) && w.key_down(VK_F10), "ein pump() löscht gesetzte Tasten nicht");
    w.post_key(VK_RETURN, false);
    check(!w.key_down(VK_RETURN) && w.key_down(VK_F10), "losgelassen: nur diese Taste oben");
    check(!w.closed(), "Escape und Tasten schließen das Fenster nicht");
}

EVERMORE_TEST(window_sdl_modes_in_background_stay_hidden) {
    WindowOptions o;
    o.visible = false;
    o.client_w = 512;
    o.client_h = 448;
    o.test_modes = true;
    Window w(o);
    check(w.mode() == DisplayMode::Window, "Start im Fenster");
    w.set_mode(DisplayMode::Borderless);
    w.pump();
    check(w.mode() == DisplayMode::Borderless && !IsWindowVisible(w.hwnd()), "randlos, weiter unsichtbar");
    w.set_mode(DisplayMode::Window);
    w.pump();
    check(w.mode() == DisplayMode::Window, "zurück ins Fenster");
}

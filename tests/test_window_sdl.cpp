// Fenster auf macOS (SDL über anvil::sdl, platform/window_sdl.cpp): unsichtbares Testfenster, Bildausgabe und Tasten.
// Das Gegenstück zu den Win32-Fenstertests in test_window.cpp (Fensternachrichten, Taskleiste), die dort nur unter
// Windows laufen.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>

#include <SDL.h>

#include "check.h"
#include "core/background.h"
#include "gfx/image.h"
#include "os_compat.h"
#include "picture_file.h"
#include "platform/window.h"
#include "re/ini.h"

using namespace evermore;
using evermore::test::check;

namespace {

constexpr bool kDown = true, kUp = false;

Image gradient_frame() {
    Image img(256, 224);
    for (int y = 0; y < img.height; ++y)
        for (int x = 0; x < img.width; ++x)
            img.at(x, y) =
                0xFF000000u | static_cast<std::uint32_t>(x << 16) | static_cast<std::uint32_t>(y << 8) | 0x40u;
    return img;
}

// The video subsystem has to be counted as initialised through SDL_InitSubSystem: after a bare SDL_VideoInit the
// window's own SDL_InitSubSystem starts over with the desktop driver.
bool start_dummy_video() {
    constexpr char kDriverVariable[] = "SDL_VIDEODRIVER";
    const char* driver = SDL_getenv(kDriverVariable);
    const std::string previous = driver ? driver : "";
    SDL_setenv(kDriverVariable, "dummy", 1);
    const bool ready = SDL_InitSubSystem(SDL_INIT_VIDEO) == 0;
    SDL_setenv(kDriverVariable, previous.c_str(), 1);
    return ready;
}

bool on_dummy_video() {
    const char* driver = SDL_GetCurrentVideoDriver();
    return driver && std::string(driver) == "dummy";
}

// A virtual display exercises normal window behavior without touching the desktop.
struct DummyVideo {
    bool background = background_mode();
    bool started = start_dummy_video();
    bool ready = started && on_dummy_video();

    DummyVideo() { set_background_mode(false); }
    DummyVideo(const DummyVideo&) = delete;
    DummyVideo& operator=(const DummyVideo&) = delete;
    DummyVideo(DummyVideo&&) = delete;
    DummyVideo& operator=(DummyVideo&&) = delete;
    ~DummyVideo() {
        if (started) SDL_QuitSubSystem(SDL_INIT_VIDEO);
        set_background_mode(background);
    }
};

void move_window(Window& window, Rect r) {
    auto* native = static_cast<SDL_Window*>(window.hwnd());
    SDL_SetWindowSize(native, r.w, r.h);
    SDL_SetWindowPosition(native, r.x, r.y);
    window.pump();
}

bool at_bounds(const Window& window, Rect r) {
    auto* native = static_cast<SDL_Window*>(window.hwnd());
    int x = 0, y = 0, w = 0, h = 0;
    SDL_GetWindowPosition(native, &x, &y);
    SDL_GetWindowSize(native, &w, &h);
    return x == r.x && y == r.y && w == r.w && h == r.h;
}

void check_zoom_overrides_remembered_size(const std::string& placement_file) {
    WindowOptions o;
    o.placement_file = placement_file;
    o.zoom = 2;
    const Window w(o);
    const Size client = w.client_size();
    check(client.w == kSnesWidth * 2 && client.h == kSnesHeight * 2, "fixed zoom wins over the remembered window size");
}

}  // namespace

EVERMORE_TEST(window_sdl_remembers_windowed_bounds) {
    const DummyVideo video;
    check(video.ready, "SDL dummy display for invisible placements");
    if (!video.ready) return;

    WindowOptions o;
    o.placement_file = (std::filesystem::path(evermore::test::out_dir()) / "window-sdl-placement.ini").u8string();
    re::IniFile ini;
    ini.set("display", "window", "windowed");
    check(ini.save(o.placement_file), "initial INI with existing display setting");

    constexpr Rect kMoved{113, 79, 538, 409};
    constexpr Rect kBeforeFullscreen{131, 103, 604, 473};
    {
        Window w(o);
        move_window(w, kMoved);
        w.close();
    }
    {
        Window w(o);
        check(at_bounds(w, kMoved), "reopening restores the moved and resized window");
        move_window(w, kBeforeFullscreen);
        w.set_mode(DisplayMode::Borderless);
        check(w.mode() == DisplayMode::Borderless && !at_bounds(w, kBeforeFullscreen), "virtual fullscreen");
        w.set_mode(DisplayMode::Window);
        check(at_bounds(w, kBeforeFullscreen), "leaving fullscreen restores the windowed bounds");
        w.set_mode(DisplayMode::Borderless);
        w.close();
    }
    {
        const Window w(o);
        check(at_bounds(w, kBeforeFullscreen), "closing in fullscreen saves the last windowed bounds");
    }
    o.client_w = kMoved.w;
    o.client_h = kMoved.h;
    {
        const Window w(o);
        check(at_bounds(w, {kBeforeFullscreen.x, kBeforeFullscreen.y, kMoved.w, kMoved.h}),
              "explicit startup size wins and keeps the remembered position");
    }

    check_zoom_overrides_remembered_size(o.placement_file);

    check(ini.load(o.placement_file) && ini.get("display", "window") == "windowed", "keeps the existing display key");
    const std::string saved = ini.text();
    for (int kind = 0; kind < 4; ++kind) {
        o.visible = kind != 0;
        o.test_modes = kind == 1;
        o.spectator = kind == 2;
        set_background_mode(kind == 3);
        {
            Window w(o);
            move_window(w, kMoved);
        }
        check(ini.load(o.placement_file) && ini.text() == saved, "non-player window leaves the INI alone");
    }
}

EVERMORE_TEST(window_sdl_explicit_window_size_and_zoom_work_together) {
    const DummyVideo video;
    check(video.ready, "SDL dummy display");
    if (!video.ready) return;

    constexpr re::WindowSize kStreamingSize{640, 480};
    constexpr bool kWidescreenOff = false;
    WindowOptions o;
    o.window_size = kStreamingSize;
    o.zoom = 2;
    Window w(o);
    const Size start = w.client_size();
    check(start.w == kStreamingSize.width && start.h == kStreamingSize.height && w.zoom() == 2,
          "an explicit startup size leaves zoom as a picture setting");
    w.set_picture_zoom(1, kWidescreenOff);
    const Size client = w.client_size();
    check(client.w == kSnesWidth && client.h == kSnesHeight && w.window_size().automatic(),
          "a live fixed zoom clears the explicit size and fits the original picture");
    check(w.set_window_size(kStreamingSize), "a new explicit size overrides the zoom resize");
    check(w.client_size().w == kStreamingSize.width && w.client_size().h == kStreamingSize.height && w.zoom() == 1,
          "the latest window size takes effect without changing the picture zoom");
}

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
    // Zum Ansehen: ein echtes Spielbild (vom Autopiloten, falls der Lauf es neben dem Testprogramm abgelegt hat).
    Image real;
    std::string err;
    if (load_png((std::filesystem::path(evermore::test::out_dir()) / "autopilot" / "02-labor.png").wstring(), real,
                 err)) {
        w.present(real);
        Image shown;
        if (w.read_back(shown))
            save_png(shown, (std::filesystem::path(evermore::test::out_dir()) / "window-sdl-spielbild.png").wstring());
        w.present(frame);
        w.read_back(got);
    }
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
    // Das Fensterbild zum Ansehen neben dem Testprogramm.
    save_png(got, (std::filesystem::path(evermore::test::out_dir()) / "window-sdl.png").wstring());
}

EVERMORE_TEST(window_sdl_keys_posted_are_seen_and_released) {
    WindowOptions o;
    o.visible = false;
    o.client_w = 512;
    o.client_h = 448;
    Window w(o);
    check(!w.key_down(VK_RETURN) && !w.key_down(VK_F10), "zuerst keine Taste unten");
    w.post_key(VK_RETURN, kDown);
    w.post_key(VK_F10, kDown);
    check(w.key_down(VK_RETURN) && w.key_down(VK_F10) && !w.key_down(VK_ESCAPE), "gedrückte Tasten sind unten");
    w.pump();
    check(w.key_down(VK_RETURN) && w.key_down(VK_F10), "ein pump() löscht gesetzte Tasten nicht");
    w.post_key(VK_RETURN, kUp);
    check(!w.key_down(VK_RETURN) && w.key_down(VK_F10), "losgelassen: nur diese Taste oben");
    check(!w.closed(), "Escape und Tasten schließen das Fenster nicht");
}

EVERMORE_TEST(window_sdl_modes_in_background_stay_hidden) {
    WindowOptions o;
    o.visible = false;
    o.test_modes = true;
    o.zoom = 1;
    Window w(o);
    check(w.mode() == DisplayMode::Window, "starts windowed");
    const Size initial = w.client_size();
    check(initial.w == kSnesWidth && initial.h == kSnesHeight, "starts at 1x in physical pixels");
    auto* native = static_cast<SDL_Window*>(w.hwnd());
    int width = 0, height = 0;
    SDL_GetWindowSize(native, &width, &height);
    SDL_SetWindowSize(native, width * 3, height * 3);
    w.pump();
    w.present(gradient_frame());
    const Size resized = w.client_size();
    const Rect one = w.image_rect();
    check(resized.w == initial.w * 3 && resized.h == initial.h * 3 && one.w == initial.w && one.h == initial.h &&
              one.x == initial.w && one.y == initial.h,
          "manual resize adds centered borders at the selected factor");
    w.set_mode(DisplayMode::Borderless);
    w.pump();
    check(w.mode() == DisplayMode::Borderless && !IsWindowVisible(w.hwnd()), "borderless stays hidden");
    const Size fullscreen = w.client_size();
    constexpr bool kWidescreenOff = false;
    w.set_picture_zoom(2, kWidescreenOff);
    check(w.client_size().w == fullscreen.w && w.client_size().h == fullscreen.h, "zoom leaves fullscreen size alone");
    w.set_mode(DisplayMode::Window);
    w.pump();
    const Size restored = w.client_size();
    check(w.mode() == DisplayMode::Window && restored.w == initial.w * 2 && restored.h == initial.h * 2,
          "the pending 2x resize is applied on return to windowed mode");
    SDL_SetWindowSize(native, width, height);
    w.pump();
    const Rect fallback = w.image_rect();
    check(fallback.w == initial.w && fallback.h == initial.h && w.zoom() == 2,
          "a smaller window temporarily falls back to 1x");
}

// Kosten eines Bildes auf der CPU (Skalieren, Ränder, SDL): nur zur Ansicht, kein Grenzwert (der Takt ist 16,7 ms).
EVERMORE_TEST(window_sdl_present_cost) {
    WindowOptions o;
    o.visible = false;
    o.client_w = 1024;  // Punkte; auf Retina doppelt so viele Pixel
    o.client_h = 896;
    Window w(o);
    const Image frame = gradient_frame();
    constexpr int kFrames = 60;
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < kFrames; ++i) w.present(frame);
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / kFrames;
    const Size cs = w.client_size();
    std::printf("     Bild %dx%d: %.2f ms je present\n", cs.w, cs.h, ms);
    check(cs.w > 0 && ms > 0, "present gemessen");
}

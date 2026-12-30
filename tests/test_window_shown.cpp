// The game window while it is shown (Windows): start size, borderless and back, resizing, the taskbar button in
// background mode, the spectator window. Every case runs on a desktop of its own (CreateDesktopW): there the window is
// really shown, activated and moved, with the sizes of the real monitor, but nobody sees it and it takes no focus.
#include <windows.h>

#include <functional>
#include <string>
#include <thread>

#include "check.h"
#include "core/background.h"
#include "display_switch.h"  // anvil, win32/
#include "platform/window.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr LPARAM kAlt = 1 << 29, kHeld = 1 << 30;

// The display mode asked for last, 0 x 0: that of the desktop. A test never changes the real one.
Size& asked_mode() {
    static Size mode;
    return mode;
}

LONG only_note_the_mode(const wchar_t*, DEVMODEW* mode, DWORD) {
    asked_mode() = mode ? Size{static_cast<int>(mode->dmPelsWidth), static_cast<int>(mode->dmPelsHeight)} : Size{};
    return DISP_CHANGE_SUCCESSFUL;
}

void on_own_desktop(bool background, const std::function<void()>& body) {
    const HDESK desktop = CreateDesktopW(L"evermore_test", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop) return skip("no desktop of its own (error " + std::to_string(GetLastError()) + ")");
    const bool before = background_mode();
    const auto display_switch = re::win32::exchange_display_switch(only_note_the_mode);
    asked_mode() = {};
    std::string error;
    std::thread([&] {
        if (!SetThreadDesktop(desktop)) {
            error = "SetThreadDesktop failed";
            return;
        }
        set_background_mode(background);
        try {
            body();
        } catch (const std::exception& e) {
            error = e.what();
        }
    }).join();
    re::win32::exchange_display_switch(display_switch);
    set_background_mode(before);
    CloseDesktop(desktop);
    check(error.empty(), "no error on the desktop of its own " + error);
}

// GDI: Direct3D 9 gives no device to every session on a desktop that is not shown.
WindowOptions shown() {
    WindowOptions o;
    o.renderer = "gdi";
    o.border = BorderMode::Black;
    return o;
}

RECT outer(const Window& w) {
    RECT r = {};
    GetWindowRect(w.hwnd(), &r);
    return r;
}

RECT monitor(const Window& w) {
    MONITORINFO info = {};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromWindow(w.hwnd(), MONITOR_DEFAULTTOPRIMARY), &info);
    return info.rcMonitor;
}

bool on_a_screen(const Window& w) {
    return MonitorFromWindow(w.hwnd(), MONITOR_DEFAULTTONULL) != nullptr;
}

bool same(const RECT& a, const RECT& b) {
    return EqualRect(&a, &b) != FALSE;
}

COLORREF pixel(const Window& w, int x, int y) {
    const HDC dc = GetDC(w.hwnd());
    const COLORREF color = GetPixel(dc, x, y);
    ReleaseDC(w.hwnd(), dc);
    return color;
}

bool has_area(const Window& w, int width, int height) {
    const Size area = w.client_size();
    return area.w == width && area.h == height;
}

// The picture shown last has the size of the client area.
bool picture_fills_the_window(Window& w) {
    Image got;
    const Size area = w.client_size();
    return w.read_back(got) && got.width == area.w && got.height == area.h;
}

void alt_enter(Window& w, LPARAM extra = 0) {
    SendMessageW(w.hwnd(), WM_SYSKEYDOWN, VK_RETURN, kAlt | extra);
    w.pump();
}

}  // namespace

EVERMORE_TEST(window_shown_starts_at_a_whole_multiple_of_the_picture) {
    on_own_desktop(false, [] {
        Window w(shown());
        w.pump();
        const Size area = w.client_size();
        const int k = area.w / kSnesWidth;
        check(k >= 1 && area.w == k * kSnesWidth && area.h == k * kSnesHeight,
              "client area " + std::to_string(area.w) + "x" + std::to_string(area.h));
        RECT work = {};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        const RECT r = outer(w);
        const int frame_w = r.right - r.left - area.w, frame_h = r.bottom - r.top - area.h;
        const int work_w = work.right - work.left, work_h = work.bottom - work.top;
        check((k + 1) * kSnesWidth + frame_w > work_w || (k + 1) * kSnesHeight + frame_h > work_h,
              "the next factor would not fit");
        check(k == 1 || (r.right - r.left <= work_w && r.bottom - r.top <= work_h), "fits the work area");
        check(IsWindowVisible(w.hwnd()) != FALSE && on_a_screen(w), "shown on the screen");
        check(pixel(w, area.w / 2, area.h / 2) == RGB(0, 0, 0), "black before the first picture");
        w.present(Image(kSnesWidth, kSnesHeight, 0xFF204060u));
        check(pixel(w, area.w / 2, area.h / 2) == RGB(0x20, 0x40, 0x60), "then the picture");
    });
}

EVERMORE_TEST(window_shown_alt_enter_covers_the_monitor_and_comes_back) {
    on_own_desktop(false, [] {
        WindowOptions o = shown();
        o.client_w = 512;
        o.client_h = 448;
        Window w(o);
        w.present(Image(kSnesWidth, kSnesHeight, 0xFF204060u));
        w.pump();
        const RECT before = outer(w);
        alt_enter(w);
        const LONG style = GetWindowLongW(w.hwnd(), GWL_STYLE);
        check(w.mode() == DisplayMode::Borderless && w.toggles() == 1, "Alt+Enter: borderless");
        check((style & WS_POPUP) != 0 && (style & WS_CAPTION) == 0 && same(outer(w), monitor(w)),
              "without a frame over the whole monitor");
        check(picture_fills_the_window(w), "drawn again in the new size");
        alt_enter(w, kHeld);
        check(w.mode() == DisplayMode::Borderless && w.toggles() == 1, "held: does not switch again");
        check(!w.key_down(VK_RETURN), "the Enter of Alt+Enter is no key");
        alt_enter(w);
        check(w.mode() == DisplayMode::Window && w.toggles() == 2 && same(outer(w), before), "back to where it was");
        check(has_area(w, 512, 448) && picture_fills_the_window(w), "with the old client area");

        w.set_mode(DisplayMode::Exclusive);
        const RECT whole = monitor(w);
        check(asked_mode().w == whole.right - whole.left && asked_mode().h == whole.bottom - whole.top,
              "exclusive keeps the resolution of the desktop");
        check(w.mode() == DisplayMode::Exclusive && same(outer(w), monitor(w)), "exclusive covers the monitor");
        w.set_mode(DisplayMode::Window);
        check(w.mode() == DisplayMode::Window && same(outer(w), before), "and comes back");
        check(asked_mode().w == 0, "the desktop has its own mode again");
        check((GetWindowLongW(w.hwnd(), GWL_EXSTYLE) & WS_EX_TOPMOST) == 0, "not above all other windows");
    });
}

EVERMORE_TEST(window_shown_alt_enter_goes_to_the_chosen_full_screen) {
    on_own_desktop(false, [] {
        WindowOptions o = shown();
        o.fullscreen = DisplayMode::Exclusive;
        Window w(o);
        w.present(Image(kSnesWidth, kSnesHeight, 0xFF204060u));
        alt_enter(w);
        check(w.mode() == DisplayMode::Exclusive && same(outer(w), monitor(w)), "Alt+Enter: exclusive");
        alt_enter(w);
        check(w.mode() == DisplayMode::Window, "and back into the window");
    });
}

EVERMORE_TEST(window_shown_draws_again_when_it_is_resized) {
    on_own_desktop(false, [] {
        WindowOptions o = shown();
        o.client_w = 512;
        o.client_h = 448;
        Window w(o);
        w.present(Image(kSnesWidth, kSnesHeight, 0xFF204060u));
        SetWindowPos(w.hwnd(), nullptr, 0, 0, 700, 600, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        w.pump();
        check(w.client_size().w > 512 && picture_fills_the_window(w), "larger: drawn in the new size");
        ShowWindow(w.hwnd(), SW_MINIMIZE);
        w.present(Image(kSnesWidth, kSnesHeight, 0xFF604020u));
        check(w.pump() && IsIconic(w.hwnd()) != FALSE, "minimised: goes on without drawing");
    });
}

EVERMORE_TEST(window_background_comes_with_a_taskbar_click_and_goes_with_close) {
    on_own_desktop(true, [] {
        WindowOptions o = shown();
        o.client_w = 512;
        o.client_h = 448;
        Window w(o);
        w.pump();
        check(IsWindowVisible(w.hwnd()) != FALSE && !on_a_screen(w), "starts outside all screens");
        alt_enter(w);
        check(w.mode() == DisplayMode::Window && w.toggles() == 0 && !on_a_screen(w), "Alt+Enter does nothing");
        w.set_mode(DisplayMode::Borderless);
        check(w.mode() == DisplayMode::Window && !on_a_screen(w), "nor does the menu");
        SendMessageW(w.hwnd(), WM_SYSCOMMAND, SC_RESTORE, 0);
        check(on_a_screen(w) && has_area(w, 512, 448), "a click on the taskbar brings it onto the screen");
        SendMessageW(w.hwnd(), WM_CLOSE, 0, 0);
        check(w.pump() && !on_a_screen(w), "its close button sends it away, the run goes on");
        SendMessageW(w.hwnd(), WM_CLOSE, 0, 0);
        check(!w.pump() && w.closed(), "outside the screens closing ends the run");
    });
}

EVERMORE_TEST(window_spectator_lies_on_its_tile_without_the_focus) {
    on_own_desktop(false, [] {
        WindowOptions o = shown();
        o.spectator = true;
        o.bounds = Rect{40, 50, 640, 560};
        Window w(o);
        w.pump();
        check(same(outer(w), RECT{40, 50, 680, 610}) && IsWindowVisible(w.hwnd()) != FALSE, "shown on the tile");
        const LONG extended = GetWindowLongW(w.hwnd(), GWL_EXSTYLE);
        check(
            (extended & WS_EX_NOACTIVATE) != 0 && (extended & WS_EX_APPWINDOW) != 0 && (extended & WS_EX_TOPMOST) == 0,
            "never activated, on the taskbar, not above all others");
        check(GetActiveWindow() != w.hwnd(), "not active");
        alt_enter(w);
        w.set_mode(DisplayMode::Borderless);
        check(w.mode() == DisplayMode::Window && w.toggles() == 0, "no full screen");

        o.bounds.reset();
        Window whole(o);
        whole.pump();
        const Size area = whole.client_size();
        check(area.w % kSnesWidth == 0 && area.h % kSnesHeight == 0 && GetActiveWindow() != whole.hwnd(),
              "without a tile: the start size, not active either");
    });
}

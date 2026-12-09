#include "platform/window.h"

#include <algorithm>
#include <exception>
#include <stdexcept>

#include "core/background.h"
#include "core/log.h"
#include "platform/presenter.h"

namespace evermore {
namespace {
const wchar_t kClassName[] = L"re-evermore";
constexpr DWORD kWindowStyle = WS_OVERLAPPEDWINDOW;

void register_class(WNDPROC proc) {
    static bool done = false;
    if (done) return;
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    // Eigenes Icon (Ressource 1 der Exe, HANDBUCH.md Abschnitt 14); im Testprogramm fehlt es, dann Standard.
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, MAKEINTRESOURCEW(32512));  // IDI_APPLICATION
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));             // IDC_ARROW
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) throw std::runtime_error("RegisterClassExW failed");
    done = true;
}
}  // namespace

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

bool alt_enter_toggles(WPARAM wp, LPARAM lp, bool background) {
    const bool alt = (lp & (1 << 29)) != 0, repeat = (lp & (1 << 30)) != 0;
    return wp == VK_RETURN && alt && !repeat && !background;
}

bool is_plain_f10(WPARAM wp, LPARAM lp) {
    return wp == VK_F10 && (lp & (1 << 29)) == 0;
}

Window::Window(const WindowOptions& options) : options_(options) {
    register_class(&Window::static_proc);
    const bool background = background_mode();
    int cw = options.client_w, ch = options.client_h;
    if (cw <= 0 || ch <= 0) {
        // Startgröße: größtes ganzes Vielfaches der SNES-Fläche, das samt Rahmen auf die Arbeitsfläche passt.
        RECT work = {0, 0, 1280, 720};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        RECT frame = {0, 0, 0, 0};
        AdjustWindowRectExForDpi(&frame, kWindowStyle, FALSE, 0, GetDpiForSystem());
        const int k = fitting_scale(work.right - work.left, work.bottom - work.top, frame.right - frame.left,
                                    frame.bottom - frame.top);
        cw = kSnesWidth * k;
        ch = kSnesHeight * k;
    }
    RECT r = {0, 0, cw, ch};
    AdjustWindowRectExForDpi(&r, kWindowStyle, FALSE, 0, GetDpiForSystem());
    // WS_EX_APPWINDOW: ohne ihn fehlt ein Fenster mit WS_EX_NOACTIVATE in der Taskleiste.
    const DWORD extended = options.spectator ? WS_EX_NOACTIVATE | WS_EX_APPWINDOW : 0;
    const Rect outer = options.bounds.value_or(Rect{CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top});
    hwnd_ = CreateWindowExW(extended, kClassName, options.title.c_str(), kWindowStyle, outer.x, outer.y, outer.w,
                            outer.h, nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd_) throw std::runtime_error("CreateWindowExW failed");
    plan_ = show_plan(options.visible, background, options.spectator);
    show_for_plan();
    if (options.start_mode != DisplayMode::Window) set_mode(options.start_mode);
}

void Window::show_for_plan() {
    switch (plan_) {
        case ShowPlan::Hidden:
            break;
        case ShowPlan::Normal:
            ShowWindow(hwnd_, SW_SHOWNORMAL);
            UpdateWindow(hwnd_);
            break;
        case ShowPlan::BottomNoActivate:
            // Nicht ShowWindow: das erste ShowWindow eines Prozesses ersetzt Windows durch die Startangabe des
            // Aufrufers (aus der Shell SW_SHOWNORMAL) und aktiviert dann doch (HANDBUCH.md Abschnitt 18).
            SetWindowPos(hwnd_, HWND_BOTTOM, kBackgroundPos, kBackgroundPos, 0, 0,
                         SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            offscreen_ = true;
            break;
        case ShowPlan::TopNoActivate:
            SetWindowPos(hwnd_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            break;
    }
}

Window::~Window() {
    presenter_.reset();  // verlässt ein exklusives Vollbild, bevor das Fenster verschwindet
    if (hwnd_) {
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
    }
}

void Window::close() {
    force_close_ = true;
    if (hwnd_) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
}

bool Window::is_taskbar_click(UINT msg, WPARAM wp) {
    const WPARAM cmd = wp & 0xFFF0;
    return (msg == WM_ACTIVATE && LOWORD(wp) != WA_INACTIVE) ||
           (msg == WM_SYSCOMMAND && (cmd == SC_MINIMIZE || cmd == SC_RESTORE));
}

void Window::reveal(bool show) {
    if (!hwnd_ || (show && !offscreen_) || (!show && !revealed_)) return;
    revealed_ = show;
    offscreen_ = !show;
    int x = kBackgroundPos, y = kBackgroundPos;
    RECT area = {}, outer = {};
    if (show && SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0) && GetWindowRect(hwnd_, &outer)) {
        x = std::max<int>(area.left, area.left + (area.right - area.left - (outer.right - outer.left)) / 2);
        y = std::max<int>(area.top, area.top + (area.bottom - area.top - (outer.bottom - outer.top)) / 2);
    }
    SetWindowPos(hwnd_, show ? HWND_TOP : HWND_BOTTOM, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}

std::string Window::renderer() const {
    if (presenter_) return presenter_->name();
    return presenter_failed_ ? "GDI" : "none";
}

bool Window::modes_allowed() const {
    // Im Hintergrundmodus nie Vollbild (Abschnitt 18); unsichtbare Testfenster dürfen es durchspielen.
    if (options_.spectator) return false;
    return !background_mode() || (options_.test_modes && !IsWindowVisible(hwnd_));
}

void Window::set_mode(DisplayMode mode) {
    if (mode == mode_ || !modes_allowed()) return;
    // Exklusiv nur mit echtem Gerät und nie im Hintergrundmodus; im Test wird es randlos durchgespielt.
    const bool exclusive = mode == DisplayMode::Exclusive && !background_mode() && presenter_;
    const bool visible = IsWindowVisible(hwnd_) != FALSE;
    if (mode == DisplayMode::Window) {
        if (mode_ == DisplayMode::Exclusive && presenter_) presenter_->set_exclusive(false);  // erst das Gerät
        SetWindowLongPtrW(hwnd_, GWL_STYLE, kWindowStyle | (visible ? WS_VISIBLE : 0));
        WINDOWPLACEMENT wp = placement_;
        wp.length = sizeof(wp);
        wp.showCmd = visible ? SW_SHOWNOACTIVATE : SW_HIDE;
        SetWindowPlacement(hwnd_, &wp);
        SetWindowPos(hwnd_, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_FRAMECHANGED | (visible ? 0 : SWP_NOZORDER));
    } else {
        if (mode_ == DisplayMode::Window) {
            placement_.length = sizeof(placement_);
            GetWindowPlacement(hwnd_, &placement_);
        }
        MONITORINFO mi = {};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST), &mi);
        const RECT m = mi.rcMonitor;
        SetWindowLongPtrW(hwnd_, GWL_STYLE, WS_POPUP | (visible ? WS_VISIBLE : 0));
        SetWindowPos(hwnd_, nullptr, m.left, m.top, m.right - m.left, m.bottom - m.top,
                     SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        if (exclusive) presenter_->set_exclusive(true);
    }
    mode_ = exclusive || mode != DisplayMode::Exclusive ? mode : DisplayMode::Borderless;
    redraw();
}

int Window::wide_width() const {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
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

Size Window::client_size() const {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    return {rc.right - rc.left, rc.bottom - rc.top};
}

void Window::present(const Image& image, const Image* overlay) {
    image_ = image;
    overlay_ = overlay ? *overlay : Image();
    redraw();
}

void Window::redraw() {
    if (image_.width <= 0) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) return;  // minimiert: nichts zu zeichnen
    const float s = display_scale(cw, ch, image_.width, image_.height, options_.integer_scale, options_.allow_crop);
    rect_ = display_rect(cw, ch, image_.width, image_.height, s);
    auto create = [&]() {
        try {
            presenter_ = make_presenter(options_.renderer, hwnd_);
            presenter_->set_vsync(!options_.spectator);
            log_line("Anzeige: " + presenter_->describe());
        } catch (const std::exception& e) {
            presenter_failed_ = true;
            log_line(std::string("Anzeige: GDI, weil ") + e.what());
        }
    };
    if (!presenter_ && !presenter_failed_) create();
    if (presenter_ &&
        !presenter_->draw(image_, cw, ch, rect_, options_.border, overlay_.width > 0 ? &overlay_ : nullptr) &&
        presenter_->lost()) {
        // Gerät verloren: einmal neu anlegen (Hardware, sonst WARP) und das exklusive Vollbild wiederherstellen.
        log_line("Anzeige: Gerät verloren, lege es neu an");
        presenter_.reset();
        create();
        if (presenter_ && mode_ == DisplayMode::Exclusive && !presenter_->set_exclusive(true))
            mode_ = DisplayMode::Borderless;
        if (presenter_)
            presenter_->draw(image_, cw, ch, rect_, options_.border, overlay_.width > 0 ? &overlay_ : nullptr);
    }
    if (presenter_) {
        ValidateRect(hwnd_, nullptr);
    } else {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

bool Window::read_back(Image& out) {
    if (presenter_) return presenter_->read_back(out);
    if (image_.width <= 0) return false;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    out = compose(image_, rc.right - rc.left, rc.bottom - rc.top, rect_, options_.border,
                  overlay_.width > 0 ? &overlay_ : nullptr);
    return true;
}

void Window::paint_gdi(HDC dc) {
    // Rückfall ohne Direct3D: Software-Referenz (gleiche Formel wie der Shader) per StretchDIBits 1:1.
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
    if (image_.width <= 0 || cw <= 0 || ch <= 0) {
        FillRect(dc, &rc, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        return;
    }
    const Image out = compose(image_, cw, ch, rect_, options_.border, overlay_.width > 0 ? &overlay_ : nullptr);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = out.width;
    bi.bmiHeader.biHeight = -out.height;  // oben nach unten
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(dc, 0, 0, static_cast<DWORD>(out.width), static_cast<DWORD>(out.height), 0, 0, 0,
                      static_cast<UINT>(out.height), out.pixels.data(), &bi, DIB_RGB_COLORS);
}

bool Window::pump() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) closed_ = true;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return !closed_;
}

LRESULT CALLBACK Window::static_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* self = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    }
    if (msg == WM_GETMINMAXINFO) {
        // Kommt vor WM_NCCREATE: Grenze für Fenster größer als der Monitor (4K-Aufnahmen), HANDBUCH.md Abschnitt 4.
        auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
        mm->ptMaxTrackSize.x = mm->ptMaxTrackSize.y = 16384;
        return 0;
    }
    auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    return self->background_message(msg, wp) ? 0 : self->proc(msg, wp, lp);
}

// Wer ein Hintergrundfenster in der Taskleiste anklickt, will zusehen; X schickt es wieder weg. true: behandelt.
bool Window::background_message(UINT msg, WPARAM wp) {
    if (offscreen_ && is_taskbar_click(msg, wp)) {
        reveal(true);
        return true;
    }
    if (revealed_ && msg == WM_CLOSE && !force_close_) {
        reveal(false);
        return true;
    }
    return false;
}

LRESULT Window::proc(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {  // NOLINT(bugprone-switch-missing-default-case): Rest unten an DefWindowProcW
        case WM_CLOSE:
            closed_ = true;
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) redraw();
            return 0;
        case WM_PAINT: {
            if (presenter_) {
                redraw();
                ValidateRect(hwnd_, nullptr);
                return 0;
            }
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd_, &ps);
            paint_gdi(dc);
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_SYSKEYDOWN:
            if (wp == VK_RETURN && (lp & (1 << 29))) {
                // Alt+Enter: umschalten, aber keine Taste setzen (sonst bestätigt ein Menü), nie an DefWindowProc.
                if (alt_enter_toggles(wp, lp, !modes_allowed())) {
                    set_mode(mode_ == DisplayMode::Window ? options_.fullscreen : DisplayMode::Window);
                    ++toggles_;
                }
                return 0;
            }
            if (wp < 256) keys_[wp] = true;
            // F10 ohne Alt ist eine Systemtaste (WM_SYSKEY*): DefWindowProc öffnete damit die Menüleiste (SC_KEYMENU)
            // und hielte die Hauptschleife an. Hier ist F10 eine Entwicklertaste (Laden, debug/debug_keys.h).
            if (is_plain_f10(wp, lp)) return 0;
            break;  // Alt+F4 und das Systemmenü bleiben bei DefWindowProc
        case WM_SYSCHAR:
            if (wp == VK_RETURN) return 0;  // sonst Warnton
            break;
        case WM_KEYDOWN:
            if (wp < 256) keys_[wp] = true;
            return 0;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (wp < 256) keys_[wp] = false;
            if (msg == WM_KEYUP || is_plain_f10(wp, lp)) return 0;
            break;
        case WM_LBUTTONDOWN:
            // Das Zuschauerfenster nimmt nie selbst den Fokus (WS_EX_NOACTIVATE): erst ein Klick holt ihn, für Esc, +
            // und -.
            if (options_.spectator) SetForegroundWindow(hwnd_);
            break;
        case WM_KILLFOCUS:
            keys_.fill(false);
            break;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) keys_.fill(false);
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

}  // namespace evermore

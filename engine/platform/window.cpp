#include "platform/window.h"

#include <algorithm>
#include <stdexcept>

#include "core/background.h"

namespace evermore {
namespace {
const wchar_t kClassName[] = L"re-evermore";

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

ShowPlan show_plan(bool visible, bool background) {
    if (!visible) return ShowPlan::Hidden;
    return background ? ShowPlan::BottomNoActivate : ShowPlan::Normal;
}

Window::Window(const WindowOptions& options) {
    register_class(&Window::static_proc);
    const DWORD style = WS_OVERLAPPEDWINDOW;
    const bool background = background_mode();
    int cw = options.client_w, ch = options.client_h;
    if (cw <= 0 || ch <= 0) {
        // Startgröße: größtes ganzes Vielfaches der SNES-Fläche, das samt Rahmen auf die Arbeitsfläche passt.
        RECT work = {0, 0, 1280, 720};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        RECT frame = {0, 0, 0, 0};
        AdjustWindowRectExForDpi(&frame, style, FALSE, 0, GetDpiForSystem());
        const int k = fitting_scale(work.right - work.left, work.bottom - work.top, frame.right - frame.left,
                                    frame.bottom - frame.top);
        cw = kSnesWidth * k;
        ch = kSnesHeight * k;
    }
    RECT r = {0, 0, cw, ch};
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, GetDpiForSystem());
    hwnd_ = CreateWindowExW(0, kClassName, options.title.c_str(), style, CW_USEDEFAULT, CW_USEDEFAULT,
                            r.right - r.left, r.bottom - r.top, nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (!hwnd_) throw std::runtime_error("CreateWindowExW failed");
    plan_ = show_plan(options.visible, background);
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
        SetWindowPos(hwnd_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        break;
    }
}

Window::~Window() {
    if (hwnd_) {
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
    }
}

void Window::close() {
    if (hwnd_) PostMessageW(hwnd_, WM_CLOSE, 0, 0);
}

void Window::present(const Image& image) {
    image_ = image;
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void Window::paint(HDC dc) {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
    if (image_.width <= 0 || image_.height <= 0) {
        FillRect(dc, &rc, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        return;
    }
    int k = std::min(cw / image_.width, ch / image_.height);
    if (k < 1) k = 1;
    const int w = image_.width * k, h = image_.height * k;
    const int x = (cw - w) / 2, y = (ch - h) / 2;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = image_.width;
    bi.bmiHeader.biHeight = -image_.height;  // oben nach unten
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchDIBits(dc, x, y, w, h, 0, 0, image_.width, image_.height, image_.pixels.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    // Ränder schwarz, ohne das Bild zu übermalen (kein Flackern).
    ExcludeClipRect(dc, x, y, x + w, y + h);
    FillRect(dc, &rc, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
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
    return self ? self->proc(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT Window::proc(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE:
        closed_ = true;
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd_, &ps);
        paint(dc);
        EndPaint(hwnd_, &ps);
        return 0;
    }
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

}  // namespace evermore

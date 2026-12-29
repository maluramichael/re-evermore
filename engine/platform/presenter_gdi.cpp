#include "platform/presenter_gdi.h"

namespace evermore {

// NOLINTNEXTLINE(readability-function-size): sechs Parameter hat die Schnittstelle Presenter
bool PresenterGdi::draw(const Image& frame, int target_w, int target_h, const Rect& r, BorderMode border,
                        const Image* overlay) {
    if (target_w <= 0 || target_h <= 0 || frame.width <= 0 || frame.height <= 0) return false;
    last_ = compose(frame, target_w, target_h, r, border, overlay);
    draw_performance(last_, performance());
    if (!hwnd_) return true;
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = last_.width;
    bi.bmiHeader.biHeight = -last_.height;  // oben nach unten
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    HDC dc = GetDC(hwnd_);
    if (!dc) return false;
    SetDIBitsToDevice(dc, 0, 0, static_cast<DWORD>(last_.width), static_cast<DWORD>(last_.height), 0, 0, 0,
                      static_cast<UINT>(last_.height), last_.pixels.data(), &bi, DIB_RGB_COLORS);
    ReleaseDC(hwnd_, dc);
    return true;
}

bool PresenterGdi::read_back(Image& out) {
    if (last_.width <= 0) return false;
    out = last_;
    return true;
}

}  // namespace evermore

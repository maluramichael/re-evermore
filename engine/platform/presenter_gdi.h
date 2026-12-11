#pragma once
// Bildausgabe ohne Grafikgerät (HANDBUCH.md Abschnitt 3): die Software-Referenz (display.h compose) wird mit
// SetDIBitsToDevice 1:1 ins Fenster kopiert. Läuft auf jedem Windows und ohne Gerät; Rückfall, wenn Direct3D 9 fehlt
// oder nicht startet, und mit -renderer gdi die Wahl.
#include <memory>
#include <string>

#include "platform/presenter.h"

namespace evermore {

class PresenterGdi final : public Presenter {
public:
    // hwnd = nullptr: nur offscreen (Tests).
    explicit PresenterGdi(HWND hwnd) : hwnd_(hwnd) {}

    std::string name() const override { return "GDI"; }
    std::string describe() const override { return "GDI (Software)"; }
    bool draw(const Image& frame, int target_w, int target_h, const Rect& r, BorderMode border,
              const Image* overlay = nullptr) override;
    bool read_back(Image& out) override;
    bool set_exclusive(bool) override {
        return false;
    }  // kein Gerät, kein exklusives Vollbild (das Fenster macht randlos)
    void set_vsync(bool) override {}
    bool lost() const override { return false; }

private:
    HWND hwnd_;
    Image last_;
};

}  // namespace evermore

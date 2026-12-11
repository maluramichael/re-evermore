#pragma once
// Bildausgabe über Direct3D 9 (HANDBUCH.md Abschnitt 3), läuft ab Windows XP. d3d9.dll wird zur Laufzeit geladen
// (kein d3d9.lib, kein D3DX): fehlt DirectX 9 oder gibt es kein HAL-Gerät, wirft der Konstruktor, und das Fenster
// zeichnet mit GDI.
//
// Das Bild entsteht wie bei GDI mit der Software-Referenz (display.h compose): Direct3D bekommt das fertige Bild in
// Größe der Zeichenfläche und zeigt es 1:1 an. So sind Direct3D, GDI und Tests pixelgleich, ohne dass Shader oder
// ein Filter die Rechnung ändern (Punktabtastung am Bildrand wäre sonst je Treiber anders).
#include <memory>
#include <string>

#include "platform/presenter.h"

namespace evermore {

class PresenterD3D9 final : public Presenter {
public:
    // hwnd = nullptr: nur offscreen (Tests, kein Present). Wirft std::runtime_error ohne Gerät.
    explicit PresenterD3D9(HWND hwnd);
    ~PresenterD3D9() override;
    PresenterD3D9(const PresenterD3D9&) = delete;
    PresenterD3D9& operator=(const PresenterD3D9&) = delete;
    PresenterD3D9(PresenterD3D9&&) = delete;
    PresenterD3D9& operator=(PresenterD3D9&&) = delete;

    std::string name() const override { return "Direct3D 9"; }
    std::string describe() const override;
    bool draw(const Image& frame, int target_w, int target_h, const Rect& r, BorderMode border,
              const Image* overlay = nullptr) override;
    bool read_back(Image& out) override;   // GetRenderTargetData der Zeichenfläche
    bool set_exclusive(bool on) override;  // Reset mit Vollbild im Desktopmodus
    void set_vsync(bool on) override;
    bool lost() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

}  // namespace evermore

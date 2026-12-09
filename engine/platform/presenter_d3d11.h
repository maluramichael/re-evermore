#pragma once
// Bildausgabe über Direct3D 11 (HANDBUCH.md Abschnitt 3 "ohne XP-Ziel"): erst ein Hardware-Gerät, sonst WARP, der
// Software-Rasterer von Direct3D 11 (auf jedem Windows ab 10). Gezeichnet wird in ein eigenes Ziel in der Größe der
// Zeichenfläche; das wird in den Bildspeicher des Fensters kopiert und kann für -shot und Bildtests ausgelesen
// werden (read_back). Der Shader liest das Bild ganzzahlig (Texture.Load, kein Filter), damit Hardware, WARP und die
// Software-Referenz (display.h compose) pixelgleich sind; nur die unscharfen Ränder werden bilinear gestreckt.
//
// DXGI bekommt kein eigenes Alt+Enter (MakeWindowAssociation), das macht das Fenster selbst (Abschnitt 7).
#include <memory>
#include <string>

#include "platform/presenter.h"

namespace evermore {

class PresenterD3D11 final : public Presenter {
public:
    enum class Driver { Auto, Hardware, Warp };

    // hwnd = nullptr: nur offscreen (Tests). Wirft std::runtime_error, wenn das gewünschte Gerät nicht geht.
    PresenterD3D11(HWND hwnd, Driver driver);
    ~PresenterD3D11() override;
    PresenterD3D11(const PresenterD3D11&) = delete;
    PresenterD3D11& operator=(const PresenterD3D11&) = delete;

    std::string name() const override;
    std::string describe() const override;
    bool draw(const Image& frame, int target_w, int target_h, const Rect& r, BorderMode border,
              const Image* overlay = nullptr) override;
    bool read_back(Image& out) override;   // Kopie über eine Staging-Textur
    bool set_exclusive(bool on) override;  // über DXGI
    void set_vsync(bool on) override;
    bool lost() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

}  // namespace evermore

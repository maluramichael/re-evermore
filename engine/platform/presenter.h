#pragma once
// Bildausgabe über Direct3D 11 (HANDBUCH.md Abschnitt 3 "ohne XP-Ziel"): erst ein Hardware-Gerät, sonst WARP, der
// Software-Rasterer von Direct3D 11 (auf jedem Windows ab 10). Gezeichnet wird in ein eigenes Ziel in der Größe der
// Zeichenfläche; das wird in den Bildspeicher des Fensters kopiert und kann für -shot und Bildtests ausgelesen
// werden (read_back). Der Shader liest das Bild ganzzahlig (Texture.Load, kein Filter), damit Hardware, WARP und die
// Software-Referenz (display.h compose) pixelgleich sind; nur die unscharfen Ränder werden bilinear gestreckt.
//
// DXGI bekommt kein eigenes Alt+Enter (MakeWindowAssociation), das macht das Fenster selbst (Abschnitt 7).
#include <windows.h>

#include <memory>
#include <string>

#include "gfx/image.h"
#include "platform/display.h"

namespace evermore {

class Presenter {
public:
    enum class Driver { Auto, Hardware, Warp };

    // hwnd = nullptr: nur offscreen (Tests). Wirft std::runtime_error, wenn weder Hardware noch WARP gehen.
    Presenter(HWND hwnd, Driver driver = Driver::Auto);
    ~Presenter();
    Presenter(const Presenter&) = delete;
    Presenter& operator=(const Presenter&) = delete;

    bool warp() const;
    std::string describe() const;  // Gerät und Grund für den Protokolleintrag

    // Zeichnet frame in ein Ziel target_w x target_h (Bild in r, Rest nach border) und zeigt es im Fenster.
    // false, wenn nicht gezeichnet werden konnte (Größe 0, Gerät verloren).
    bool draw(const Image& frame, int target_w, int target_h, const Rect& r, BorderMode border);
    // Gerät verloren (DXGI_ERROR_DEVICE_REMOVED/RESET): dann den Presenter verwerfen und neu anlegen.
    bool lost() const;

    // Inhalt des letzten Ziels als Bild (Kopie über eine Staging-Textur).
    bool read_back(Image& out);

    // Exklusives Vollbild über DXGI (nur außerhalb des Hintergrundmodus aufrufen).
    bool set_exclusive(bool on);

private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

}  // namespace evermore

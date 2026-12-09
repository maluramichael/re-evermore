#pragma once
// Bildausgabe als austauschbare Schnittstelle (HANDBUCH.md Abschnitt 3): das Fenster und die Tests kennen nur
// Presenter und die Fabrik make_presenter; die Umsetzungen liegen daneben (heute platform/presenter_d3d11).
//
// Heute bekommt jede Umsetzung ein fertiges Bild (die SNES-Fläche aus dem eigenen Renderer) und zeichnet es nach
// display.h skaliert mit Rändern. Eine spätere Ausgabe ohne SNES-Grenzen (docs/plan.md) kann daneben Ebenen und
// Figuren selbst zeichnen; dafür käme ein weiterer Einstieg hinzu, draw() bleibt der Weg für fertige Bilder.
#include <windows.h>

#include <memory>
#include <string>

#include "gfx/image.h"
#include "platform/display.h"

namespace evermore {

class Presenter {
public:
    virtual ~Presenter() = default;

    // Kurzname des Geräts für Protokoll und Tests, z. B. "Direct3D 11 Hardware".
    virtual std::string name() const = 0;
    // Gerät und Grund (z. B. warum WARP statt Hardware) für den Protokolleintrag.
    virtual std::string describe() const = 0;

    // Zeichnet frame in ein Ziel target_w x target_h (Bild in r, Rest nach border) und zeigt es im Fenster.
    // false, wenn nicht gezeichnet werden konnte (Größe 0, Gerät verloren).
    // overlay (optional): Bild in der Größe des Ziels mit Alpha, nach dem Skalieren über alles gelegt (Menü in
    // Fensterauflösung).
    virtual bool draw(const Image& frame, int target_w, int target_h, const Rect& r, BorderMode border,
                      const Image* overlay = nullptr) = 0;
    // Inhalt des letzten Ziels als Bild (Größe der Zeichenfläche).
    virtual bool read_back(Image& out) = 0;
    // Exklusives Vollbild (nur außerhalb des Hintergrundmodus); false, wenn die Umsetzung es nicht kann.
    virtual bool set_exclusive(bool on) = 0;
    // Auf den Bildwechsel warten (Vorgabe) oder nicht; im Hintergrundmodus nie.
    virtual void set_vsync(bool on) = 0;
    // Gerät verloren: dann den Presenter verwerfen und über die Fabrik neu anlegen.
    virtual bool lost() const = 0;
};

// Fabrik nach Name: "d3d11" (Hardware, sonst WARP; Vorgabe), "warp" (nur WARP), "hardware" (nur Hardware, für
// Tests). hwnd = nullptr: nur offscreen. Wirft std::runtime_error bei unbekanntem Namen oder ohne Gerät.
std::unique_ptr<Presenter> make_presenter(const std::string& name, HWND hwnd);
bool known_presenter(const std::string& name);

}  // namespace evermore

#pragma once
// Anzeige-Rechnung ohne Windows-Header: Skalierung (HANDBUCH.md Abschnitt 5), Bildlage, Maus zurück, Ränder
// (Abschnitt 6). Reine Funktionen, getestet in
// tests/test_window.cpp; der Direct3D-11-Pfad (presenter) und die Software-Referenz zeichnen nach denselben Zahlen.
#include <cstdint>

#include "gfx/image.h"
#include "re/perf.h"

namespace evermore {

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool operator==(const Rect& o) const { return x == o.x && y == o.y && w == o.w && h == o.h; }
    bool operator!=(const Rect& o) const { return !(*this == o); }
};

struct Size {
    int w = 0, h = 0;
};

enum class BorderMode { Blur, Black };
enum class DisplayMode { Window, Borderless, Exclusive };

// Faktor nach Abschnitt 5: min(Breite/virt_b, Höhe/virt_h); ganzzahlig mit 10-%-Regel (aufrunden, solange höchstens
// 10 % über den Schirm ragen) und 25-%-Grenze (würde Abrunden um mehr als ein Viertel verkleinern: gebrochen), unter 1
// gebrochen. allow_crop = false verbietet das Aufrunden, solange am Bildrand Anzeige liegt (Statuszeilen der SNES-
// Fläche, solange der HUD nicht getrennt verankert ist). max_scale > 0 begrenzt nach oben.
float display_scale(int screen_w, int screen_h, int virt_w, int virt_h, bool integer, bool allow_crop = true,
                    float max_scale = 0.0f);

// Bildrechteck im Fenster: Größe virt * scale (abgerundet), mittig, Ursprung auf ganzen Pixeln (kann beim Aufrunden
// negativ werden, dann fallen die Ränder des Bildes weg).
Rect display_rect(int screen_w, int screen_h, int virt_w, int virt_h, float scale);

// Width of the widescreen picture: what a window of this size shows at the scale of the 256 x 224 picture, never less
// than 256.
int wide_picture_width(int screen_w, int screen_h, bool integer, bool allow_crop);

// Bildschirmpunkt zurück auf die virtuelle Fläche (für Maus und Tests); false außerhalb des Bildes.
bool to_virtual(const Rect& r, int virt_w, int virt_h, int sx, int sy, int& vx, int& vy);

// Quelle der unscharfen Ränder: das Bild auf 32 x 24 gemittelt (Abschnitt 6). Gestreckt und abgedunkelt wird beim
// Zeichnen (Direct3D bilinear, Faktor kBorderDim).
constexpr int kBorderW = 32, kBorderH = 24;
constexpr float kBorderDim = 0.5f;
Image border_source(const Image& frame);

// Software-Referenz des Zeichnens: Bild nächster Nachbar in r, Rest schwarz bzw. unscharf. Gleiche Pixelformel wie
// der Shader: Quelle = (Ziel - r.xy) * Bildgröße / r.wh, ganzzahlig.
// overlay (optional, Größe des Ziels): Bild mit Alpha, über alles gelegt (wie der Shader: lerp je Kanal).
Image compose(const Image& frame, int target_w, int target_h, const Rect& r, BorderMode border,
              const Image* overlay = nullptr);

// The performance display (re/perf.h) on a finished window picture, nullptr or off: nothing. Never on a game frame.
void draw_performance(Image& window_picture, re::perf::Display* display);

}  // namespace evermore

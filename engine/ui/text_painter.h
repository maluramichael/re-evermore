#pragma once
// Saubere Schrift für das Menü in Fensterauflösung (#3769): Text über GDI (macOS: CoreText; Systemschrift, geglättet)
// in ein Bild mit Alpha gezeichnet. Die Pixelschrift des Spiels bleibt im Spielbild; das Menü ist eine eigene Ebene und
// wächst mit dem UI-Maßstab.
#include <cstdint>
#include <memory>
#include <string>
#include "re/string_view.h"

#include "gfx/image.h"

namespace evermore {
namespace ui {

enum class Weight { Normal, Bold };

struct Point {
    int x = 0, y = 0;
};

class TextPainter {
public:
    // height: Zeichenhöhe in Pixeln (Zellenhöhe), weight: Normal oder Bold. face: Name der Systemschrift.
    explicit TextPainter(int height, Weight weight = Weight::Normal, const wchar_t* face = L"Segoe UI");
    int height() const { return height_; }
    // Breite des Textes (UTF-8) in Pixeln.
    int width(re::string_view text) const;
    // Zeichnet den Text mit der linken oberen Ecke bei at in argb (Alpha der Farbe ist die Deckkraft) über dst.
    void draw(Image& dst, Point at, re::string_view text, std::uint32_t argb) const;

private:
    struct Font;  // Windows: GDI-Gerätekontext und Schrift, macOS: CTFont; räumt sich selbst auf
    std::shared_ptr<const Font> font_;
    int height_;
};

}  // namespace ui
}  // namespace evermore

#pragma once
// Breitbild (#3726): wie viel Karte links und rechts vom Sichtfeld des Originals (256 Pixel) dazukommt. Reine
// Rechnung ohne Windows und ohne Zustand, damit sie sich ohne Spieldaten prüfen lässt.
#include <algorithm>
#include <cstdint>

#include "gfx/ppu.h"

namespace evermore {

// Wo das HUD (Lebensbalken von Junge und Hund) steht: im Sichtfeld des Originals oder an den Rändern des breiten Bildes
// (Junge links, Hund rechts). An den Rändern nur, solange kein Textfenster offen ist; dann steht es wie im Original.
// Breite des Sichtfelds bei 16:9 und 224 Zeilen.
constexpr int kWide16By9 = 398;

enum class WideHud : std::uint8_t { Center, Edges };

// Was das Fenster vom Breitbild will: Breite in Kartenpixeln (0 oder höchstens 256: das Bild des Originals), Lage des
// HUD und sein Maßstab (ganzzahlig, nur am Rand; die Oberfläche wächst unabhängig von der Karte).
struct WideSpec {
    int width = 0;
    WideHud hud = WideHud::Center;
    int ui_scale = 1;
};

struct WideLayout {
    int left = 0, right = 0;  // Pixel Karte links und rechts vom Sichtfeld des Originals
    int width() const { return kSnesWidth + left + right; }
    // Spalte im breiten Bild, an der das Sichtfeld des Originals beginnt.
    int center_x() const { return left; }
    bool operator==(const WideLayout& o) const { return left == o.left && right == o.right; }
    bool operator!=(const WideLayout& o) const { return !(*this == o); }
};

// want_w: gewünschte Breite in Kartenpixeln (Fensterbreite durch Faktor); view_x: Kartenpixel am linken Rand des
// Sichtfelds (BG1-Scroll); map_w: Kartenbreite in Pixeln. Das Sichtfeld bleibt mittig, solange die Karte es zulässt;
// am Kartenrand schiebt sich der Rest auf die andere Seite, ist die Karte schmaler als gewünscht, bleibt das Bild
// schmaler (das Fenster zeigt dann Rand, nur dort).
// Wie viel Karte links und rechts vom Sichtfeld das Breitbild höchstens zeigen darf (Pixel).
struct WideRoom {
    int left = 0, right = 0;
};

inline WideLayout wide_layout_within(int want_w, const WideRoom& room) {
    WideLayout l;
    const int extra = std::max(0, want_w - kSnesWidth);
    const int max_left = std::max(0, room.left);
    const int max_right = std::max(0, room.right);
    l.left = std::min(extra / 2, max_left);
    l.right = std::min(extra - l.left, max_right);
    l.left = std::min(extra - l.right, max_left);
    return l;
}

inline WideLayout wide_layout(int want_w, int view_x, int map_w) {
    return wide_layout_within(want_w, {view_x, map_w - (view_x + kSnesWidth)});
}

}  // namespace evermore

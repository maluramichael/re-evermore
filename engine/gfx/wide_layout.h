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
    int left = 0, right = 0;  // Visible map pixels beside the original view, also used for spell targeting.
    int left_border = 0, right_border = 0;
    int width() const { return kSnesWidth + left + right + left_border + right_border; }
    int center_x() const { return left_border + left; }
    bool operator==(const WideLayout& o) const {
        return left == o.left && right == o.right && left_border == o.left_border && right_border == o.right_border;
    }
    bool operator!=(const WideLayout& o) const { return !(*this == o); }
};

// Available map pixels to either side of the original view.
struct WideRoom {
    int left = 0, right = 0;
};

inline WideLayout wide_layout_within(int want_w, const WideRoom& room) {
    const int extra = std::max(want_w, kSnesWidth) - kSnesWidth;
    const int want_left = extra / 2, want_right = extra - want_left;
    const int left = std::clamp(room.left, 0, want_left);
    const int right = std::clamp(room.right, 0, want_right);
    // The presenter already centers a narrow picture. Add only the padding needed to balance the longer side.
    const int reach = std::max(left, right);
    return {left, right, std::min(want_left, reach) - left, std::min(want_right, reach) - right};
}

inline WideLayout wide_layout(int want_w, int view_x, int map_w) {
    return wide_layout_within(want_w, {view_x, map_w - (view_x + kSnesWidth)});
}

}  // namespace evermore

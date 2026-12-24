#pragma once
// Menü der Plätze (Esc) und Ladeanzeige beim Nachspielen, gezeichnet wie die Einblendung ins fertige Bild nach dem
// Renderer, nie in den PpuState. Doppelt große Schrift (8x12 Pixel je Zeichen) auf abgedunkeltem Bild:
//   oben Titel oder letzte Meldung, links die neun Plätze, rechts das Vorschaubild des gewählten (halbe Bildgröße),
//   darunter seine Angaben, unten die Tasten.
// Was in den Zeilen steht, baut game/dev_slots.h; hier wird nur gezeichnet (debug liegt unter game).
#include <array>
#include <string>
#include <vector>
#include "re/string_view.h"

#include "debug/debug_keys.h"
#include "gfx/image.h"

namespace evermore {
namespace debug {

constexpr int kMenuScale = 2;
// Zeichen je Zeile über die ganze Breite eines SNES-Bildes (256 Pixel, 4 Pixel Rand je Seite).
constexpr int kMenuLineChars = 31;

struct SlotRow {
    std::string label;  // "3 FIELD"
    bool used = false;
    bool loadable = true;  // false: gehört zu einem anderen Start (grau)
};

struct SlotMenuView {
    std::array<SlotRow, kDevSlots> rows;
    int selected = 1;
    std::vector<std::string> details;  // zum gewählten Platz
    const Image* preview = nullptr;    // gewählter Platz, halbe Bildgröße; nullptr: keins
    std::string message;               // statt des Titels, wenn gesetzt
};

// Tastenzeilen unten im Menü (je höchstens kMenuLineChars Zeichen).
std::vector<std::string> slot_menu_help();

void draw_slot_menu(Image& img, const SlotMenuView& view);

// Ladeanzeige: Bild abgedunkelt, Titel mit Prozent ("LOADING SLOT 3 45%"), Balken, darunter "ESC CANCEL".
void draw_progress(Image& img, re::string_view title, int percent);

}  // namespace debug
}  // namespace evermore

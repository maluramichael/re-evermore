#pragma once
// Entwickler-Einblendung (F1): Bildnummer, Szene, Karte, Kamera, FPS, Logik-Takt, Geschwindigkeit und die Tasten oben
// links im fertigen Bild. Ohne Einblendung erscheint die letzte Meldung (gesichert, geladen) kurz allein.
#include <cstdint>
#include <string>
#include <vector>
#include "re/string_view.h"

#include "gfx/image.h"

namespace evermore {
namespace debug {

struct OverlayInfo {
    int frame = 0;            // Bild F wie im Orakel
    long long ticks = 0;      // Logikbilder seit dem Start des Ablaufs
    std::string scene;        // Name der Szene
    int map = -1;             // Karte ($0ADB), -1 ohne Karte
    bool has_camera = false;  // Kamera nur in der Kartenszene
    int camera_x = 0, camera_y = 0;
    double fps = 0;         // gezeigte Bilder je Sekunde
    double logic_rate = 0;  // gemessene Logikbilder je Sekunde
    int logic_hz = 0;       // Sollwert (-hz)
    bool paused = false, fast = false;
    int speed = 1;                   // Stufe mit + und - (debug_keys.h kSpeeds)
    std::uint8_t hidden_layers = 0;  // kLayer* aus debug_keys.h
    int slot = 1;
    std::string message;  // letzte Meldung (gesichert, geladen, Platz leer)
};

// Zeilen der Einblendung, ohne Zeichnen (für Tests und Protokoll).
std::vector<std::string> overlay_lines(const OverlayInfo& info);

// Zeichnet die Einblendung oben links auf abgedunkeltem Grund.
void draw_overlay(Image& img, const OverlayInfo& info);

// Kurzhilfe der Entwicklertasten (Teil der Einblendung).
std::vector<std::string> help_lines();

// Nur die Meldung oben links, doppelt groß, wenn sie in die Bildbreite passt.
void draw_message(Image& img, re::string_view text);

}  // namespace debug
}  // namespace evermore

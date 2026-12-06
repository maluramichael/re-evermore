#pragma once
// Entwickler-Einblendung (F1): Bildnummer, Szene, Karte, Kamera, FPS und Logik-Takt oben links im fertigen Bild.
#include <cstdint>
#include <string>
#include <vector>

#include "gfx/image.h"

namespace evermore::debug {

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
    std::uint8_t hidden_layers = 0;  // kLayer* aus debug_keys.h
    int slot = 1;
    std::string message;  // letzte Meldung (gesichert, geladen, Platz leer)
};

// Zeilen der Einblendung, ohne Zeichnen (für Tests und Protokoll).
std::vector<std::string> overlay_lines(const OverlayInfo& info);

// Zeichnet die Einblendung oben links auf abgedunkeltem Grund.
void draw_overlay(Image& img, const OverlayInfo& info);

}  // namespace evermore::debug

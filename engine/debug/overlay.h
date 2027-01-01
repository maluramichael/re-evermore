#pragma once
// Developer overlay (F1): frame number, scene, map, camera, FPS, logic rate, speed and the keys top left in the
// finished picture. Without the overlay the last message (saved, loaded) appears briefly on its own.
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "gfx/image.h"

namespace evermore::debug {

struct OverlayInfo {
    int frame = 0;            // frame F as in the oracle
    long long ticks = 0;      // logic frames since the start of the flow
    std::string scene;        // name of the scene
    int map = -1;             // map ($0ADB), -1 without a map
    bool has_camera = false;  // camera only in the map scene
    int camera_x = 0, camera_y = 0;
    double fps = 0;         // pictures shown per second
    double logic_rate = 0;  // measured logic frames per second
    int logic_hz = 0;       // target (-hz)
    bool paused = false, fast = false;
    int speed = 1;                   // step with + and - (debug_keys.h kSpeeds)
    std::uint8_t hidden_layers = 0;  // kLayer* from debug_keys.h
    int slot = 1;
    std::string message;  // last message (saved, loaded, slot empty)
};

// Lines of the overlay, without drawing (for tests and log).
std::vector<std::string> overlay_lines(const OverlayInfo& info);

// Draws the overlay top left on a darkened ground.
void draw_overlay(Image& img, const OverlayInfo& info);

// Short help of the developer keys (part of the overlay).
std::vector<std::string> help_lines();

// Only the message top left, double size, if it fits the picture width.
void draw_message(Image& img, std::string_view text);

}  // namespace evermore::debug

#include "debug/overlay.h"

#include <algorithm>
#include <cstdio>

#include "debug/debug_keys.h"
#include "debug/debug_text.h"

namespace evermore::debug {
namespace {

constexpr int kMargin = 2;
constexpr std::uint32_t kTextColor = 0xFFFFFFFFu;
constexpr std::uint32_t kAlertColor = 0xFFFFD040u;

std::string fmt_line(const char* fmt, auto... args) {
    char buf[96];
    std::snprintf(buf, sizeof buf, fmt, args...);
    return buf;
}

std::string layer_text(std::uint8_t hidden) {
    if (!hidden) return "ALL";
    std::string s;
    if (hidden & kLayerBg1) s += "-BG1 ";
    if (hidden & kLayerBg2) s += "-BG2 ";
    if (hidden & kLayerBg3) s += "-BG3 ";
    if (hidden & kLayerObj) s += "-OBJ";
    return s;
}

}  // namespace

std::vector<std::string> overlay_lines(const OverlayInfo& i) {
    std::vector<std::string> lines;
    lines.push_back(fmt_line("FRAME %d  TICK %lld", i.frame, i.ticks));
    lines.push_back("SCENE " + i.scene);
    lines.push_back(i.map >= 0 ? fmt_line("MAP %d", i.map) : std::string("MAP -"));
    lines.push_back(i.has_camera ? fmt_line("CAM %d,%d", i.camera_x, i.camera_y) : std::string("CAM -"));
    lines.push_back(fmt_line("FPS %.1f  LOGIC %.1f/%d HZ", i.fps, i.logic_rate, i.logic_hz));
    std::string state = i.paused ? "PAUSE" : (i.fast ? "FAST" : "RUN");
    lines.push_back(state + fmt_line("  SLOT %d  LAYERS ", i.slot) + layer_text(i.hidden_layers));
    if (!i.message.empty()) lines.push_back(i.message);
    return lines;
}

void draw_overlay(Image& img, const OverlayInfo& info) {
    const std::vector<std::string> lines = overlay_lines(info);
    std::size_t widest = 0;
    for (const std::string& l : lines) widest = std::max(widest, l.size());
    const int w = static_cast<int>(widest) * kCellWidth + 2 * kMargin;
    const int h = static_cast<int>(lines.size()) * kCellHeight + 2 * kMargin;
    darken(img, 0, 0, w, h);
    int y = kMargin;
    for (std::size_t k = 0; k < lines.size(); ++k) {
        const bool alert = !info.message.empty() && k + 1 == lines.size();
        draw_text(img, kMargin, y, lines[k], alert ? kAlertColor : kTextColor);
        y += kCellHeight;
    }
}

}  // namespace evermore::debug

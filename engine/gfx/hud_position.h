#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace evermore {

constexpr int kHudPositionStep = 10;
constexpr int kHudEdges = 0;
constexpr int kHudCenter = 100;
constexpr const char* kHudPositionLabels[] = {"0%",  "10%", "20%", "30%", "40%", "50%",
                                              "60%", "70%", "80%", "90%", "100%"};

inline std::string hud_position_setting(int percent) {
    // Older launchers wrote 0 for edges and 1 for center.
    return std::to_string(percent == kHudCenter ? 1 : percent);
}

inline std::optional<int> parse_hud_position(std::string_view value) {
    if (value == "edges") return kHudEdges;
    if (value == "center") return kHudCenter;
    for (int percent = kHudEdges; percent <= kHudCenter; percent += kHudPositionStep) {
        const std::string_view label = kHudPositionLabels[percent / kHudPositionStep];
        if (value == label || value == label.substr(0, label.size() - 1)) return percent;
    }
    return std::nullopt;
}

}  // namespace evermore

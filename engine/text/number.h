#pragma once
// $80B21F: Zahl als Dezimaltext mit Komma alle drei Stellen ("67,890"), 0 als "0".
#include <cstdint>
#include <string>

namespace evermore {

inline std::string game_number(std::uint32_t n) {
    std::string out = std::to_string(n);
    for (int at = static_cast<int>(out.size()) - 3; at > 0; at -= 3) out.insert(static_cast<std::size_t>(at), 1, ',');
    return out;
}

}  // namespace evermore

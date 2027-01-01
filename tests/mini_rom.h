#pragma once
// A small ROM for the script tests, empty except for what a case puts in.
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace evermore::test {

// Mini ROM: script from $93:8000 (packed pointer 0), rest zero.
struct MiniRom {
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(0x140000, 0);
    void put(std::uint32_t snes, std::initializer_list<std::uint8_t> code) {
        std::uint32_t at = snes & 0x3FFFFF;
        for (const std::uint8_t b : code) bytes[at++] = b;
    }
};

}  // namespace evermore::test

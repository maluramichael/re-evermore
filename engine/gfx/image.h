#pragma once
// 32-Bit-Bild (0xAARRGGBB je Pixel) mit BMP-Ausgabe für -shot (HANDBUCH.md Abschnitt 21).
#include <cstdint>
#include <string>
#include <vector>

namespace evermore {

struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint32_t> pixels;

    Image() = default;
    Image(int w, int h, std::uint32_t fill = 0xFF000000u) : width(w), height(h), pixels(static_cast<std::size_t>(w) * h, fill) {}
    std::uint32_t& at(int x, int y) { return pixels[static_cast<std::size_t>(y) * width + x]; }
    std::uint32_t at(int x, int y) const { return pixels[static_cast<std::size_t>(y) * width + x]; }
};

// SNES-Farbe (BGR555) nach 0xFFRRGGBB, 5 Bit auf 8 Bit gestreckt (v << 3 | v >> 2).
std::uint32_t bgr555_to_argb(std::uint16_t c);

// Schreibt ein 24-Bit-BMP (unten nach oben). false bei Schreibfehler.
bool save_bmp(const Image& img, const std::wstring& path);

}  // namespace evermore

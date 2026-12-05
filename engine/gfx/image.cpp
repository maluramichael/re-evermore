#include "gfx/image.h"

#include <cstdio>

namespace evermore {

std::uint32_t bgr555_to_argb(std::uint16_t c) {
    const unsigned r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
    const unsigned r8 = r << 3 | r >> 2, g8 = g << 3 | g >> 2, b8 = b << 3 | b >> 2;
    return 0xFF000000u | r8 << 16 | g8 << 8 | b8;
}

bool save_bmp(const Image& img, const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f) return false;
    const int row = (img.width * 3 + 3) & ~3;
    const std::uint32_t data_size = static_cast<std::uint32_t>(row * img.height);
    auto put16 = [&](std::uint16_t v) { std::fputc(v & 0xFF, f); std::fputc(v >> 8, f); };
    auto put32 = [&](std::uint32_t v) { put16(static_cast<std::uint16_t>(v)); put16(static_cast<std::uint16_t>(v >> 16)); };
    std::fputc('B', f);
    std::fputc('M', f);
    put32(54 + data_size);
    put32(0);
    put32(54);
    put32(40);
    put32(static_cast<std::uint32_t>(img.width));
    put32(static_cast<std::uint32_t>(img.height));
    put16(1);
    put16(24);
    put32(0);
    put32(data_size);
    put32(2835);
    put32(2835);
    put32(0);
    put32(0);
    std::vector<std::uint8_t> line(static_cast<std::size_t>(row), 0);
    for (int y = img.height - 1; y >= 0; --y) {
        for (int x = 0; x < img.width; ++x) {
            const std::uint32_t p = img.at(x, y);
            line[static_cast<std::size_t>(3 * x)] = static_cast<std::uint8_t>(p);
            line[static_cast<std::size_t>(3 * x + 1)] = static_cast<std::uint8_t>(p >> 8);
            line[static_cast<std::size_t>(3 * x + 2)] = static_cast<std::uint8_t>(p >> 16);
        }
        std::fwrite(line.data(), 1, line.size(), f);
    }
    const bool ok = std::ferror(f) == 0;
    std::fclose(f);
    return ok;
}

}  // namespace evermore

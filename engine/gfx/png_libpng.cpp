// Reads and writes PNG on Linux with libpng, the counterpart of png.cpp (WIC) and png_imageio.cpp. Only for picture
// tests.
#include <png.h>

#include <vector>

#include "core/utf8.h"
#include "gfx/png.h"

namespace evermore {

bool load_png(const std::wstring& path, Image& out, std::string& error) {
    png_image file = {};
    file.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&file, narrow(path).c_str())) return error = file.message, false;
    file.format = PNG_FORMAT_BGRA;
    Image img(static_cast<int>(file.width), static_cast<int>(file.height));
    if (!png_image_finish_read(&file, nullptr, img.pixels.data(), 0, nullptr)) return error = file.message, false;
    for (auto& p : img.pixels) p |= 0xFF000000u;  // the alpha is always full
    out = std::move(img);
    return true;
}

bool save_png(const Image& img, const std::wstring& path) {
    if (img.width <= 0 || img.height <= 0) return false;
    std::vector<std::uint8_t> rgb;
    rgb.reserve(img.pixels.size() * 3);
    for (const std::uint32_t p : img.pixels)
        for (const int shift : {16, 8, 0}) rgb.push_back(static_cast<std::uint8_t>(p >> shift));
    png_image file = {};
    file.version = PNG_IMAGE_VERSION;
    file.width = static_cast<png_uint_32>(img.width);
    file.height = static_cast<png_uint_32>(img.height);
    file.format = PNG_FORMAT_RGB;
    return png_image_write_to_file(&file, narrow(path).c_str(), 0, rgb.data(), 0, nullptr) != 0;
}

}  // namespace evermore

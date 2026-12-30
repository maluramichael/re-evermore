#pragma once
// PNG for the picture tests over anvil's re/png.h: load_png gives full alpha, save_png writes RGB.
#include "core/utf8.h"
#include "gfx/image.h"
#include "re/file.h"
#include "re/png.h"
namespace evermore {
inline bool load_png(const std::wstring& path, Image& out, std::string& error) {
    std::string d;
    re::Pixels p;
    error = "file not readable";
    if (!re::read_file(narrow(path), &d) ||
        !re::decode_png({reinterpret_cast<const std::uint8_t*>(d.data()), d.size()}, &p, &error))
        return false;
    for (auto& c : p.argb) c |= 0xFF000000u;
    return out.width = p.width, out.height = p.height, out.pixels = std::move(p.argb), true;
}
inline bool save_png(const Image& i, const std::wstring& path) {
    return re::write_png(narrow(path), i.pixels.data(), i.width, i.height);
}
}  // namespace evermore

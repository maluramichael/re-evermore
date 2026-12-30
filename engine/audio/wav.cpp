#include "audio/wav.h"

#include <string>

#include "core/utf8.h"
#include "re/file.h"

namespace evermore::audio {

bool write_wav(const std::wstring& path, const std::vector<std::int16_t>& lr, int rate) {
    const std::uint32_t data = static_cast<std::uint32_t>(lr.size() * 2);
    std::vector<std::uint8_t> out;
    out.reserve(44 + static_cast<std::size_t>(data));
    auto text = [&out](const std::string& t) { out.insert(out.end(), t.begin(), t.end()); };
    auto u16 = [&out](std::uint16_t v) {
        out.push_back(static_cast<std::uint8_t>(v));
        out.push_back(static_cast<std::uint8_t>(v >> 8));
    };
    auto u32 = [&u16](std::uint32_t v) {
        u16(static_cast<std::uint16_t>(v));
        u16(static_cast<std::uint16_t>(v >> 16));
    };
    text("RIFF");
    u32(36 + data);
    text("WAVEfmt ");
    u32(16);
    u16(1);  // PCM
    u16(2);
    u32(static_cast<std::uint32_t>(rate));
    u32(static_cast<std::uint32_t>(rate) * 4);
    u16(4);
    u16(16);
    text("data");
    u32(data);
    for (const std::int16_t v : lr) u16(static_cast<std::uint16_t>(v));
    return re::write_file(narrow(path), out);
}

}  // namespace evermore::audio

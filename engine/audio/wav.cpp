#include "audio/wav.h"

#include <cstdio>

#include "core/file_open.h"

namespace evermore {
namespace audio {

bool write_wav(const std::wstring& path, const std::vector<std::int16_t>& lr, int rate) {
    FILE* f = open_file(path, L"wb");
    if (!f) return false;
    const std::uint32_t data = static_cast<std::uint32_t>(lr.size() * 2);
    auto u32 = [f](std::uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [f](std::uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f);
    u32(36 + data);
    std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16);
    u16(1);  // PCM
    u16(2);
    u32(static_cast<std::uint32_t>(rate));
    u32(static_cast<std::uint32_t>(rate) * 4);
    u16(4);
    u16(16);
    std::fwrite("data", 1, 4, f);
    u32(data);
    std::fwrite(lr.data(), 2, lr.size(), f);
    return std::fclose(f) == 0;
}

}  // namespace audio
}  // namespace evermore

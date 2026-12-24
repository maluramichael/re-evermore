#pragma once
// 16-Bit-Stereo-WAV schreiben (zum Anhören von Testausgaben, nicht im Spiel).
#include <cstdint>
#include <string>
#include <vector>

namespace evermore {
namespace audio {

bool write_wav(const std::wstring& path, const std::vector<std::int16_t>& lr, int rate);

}  // namespace audio
}  // namespace evermore

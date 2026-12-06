#pragma once
// 16-Bit-Stereo-WAV schreiben (zum Anhören von Testausgaben, nicht im Spiel).
#include <cstdint>
#include <string>
#include <vector>

namespace evermore::audio {

bool write_wav(const std::wstring& path, const std::vector<std::int16_t>& lr, int rate);

}  // namespace evermore::audio

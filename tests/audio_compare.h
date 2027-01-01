#pragma once
// Shared helpers of the sound tests: the engine's driver (audio::Driver) against the real driver in the reference APU
// (audio_oracle), and the folder of the local Mesen2 dumps.
#include <cstdint>
#include <string>
#include <vector>

#include "audio_oracle.h"

namespace evermore::test {

// Folder of the APU dumps: <rom folder>/../apu/ (not in the repo).
std::string apu_dir(const std::string& rom_dir);
std::string hex(unsigned value, int width);

struct CompareOptions {
    std::vector<std::int16_t>* reference = nullptr;  // receives the output of the original
    std::vector<std::uint32_t>* coverage = nullptr;  // counts the instruction addresses of the original (64 Ki entries)
    const std::uint8_t* aram = nullptr;              // sound RAM of the engine side only, instead of the dump (64 KiB)
};

// Engine against original, both from the dump start (entry into the driver) with the same commands of the SNES CPU:
// same flow points at the same cycle, same DSP writes (cycle, register, value) and bit-identical
// 32 kHz output over n samples. Reports every check with label; true when everything is equal.
bool compare_driver(const std::string& label, const ApuDump& start, const std::vector<PortWrite>& writes, std::size_t n,
                    const CompareOptions& options = {});

}  // namespace evermore::test

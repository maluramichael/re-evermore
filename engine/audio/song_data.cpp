#include "audio/song_data.h"

#include <algorithm>

namespace evermore::audio {
namespace {

// SNES-Adresse (HiROM, Bänke $80-$FF oder $C0-$FF gespiegelt) -> Dateiversatz.
std::uint32_t file_offset(std::uint32_t bank, std::uint32_t addr) { return ((bank & 0x3F) << 16) | (addr & 0xFFFF); }

}  // namespace

std::vector<UploadBlock> upload_script(const std::vector<std::uint8_t>& rom, int song, std::string& err) {
    std::vector<UploadBlock> out;
    const std::uint32_t t = kSongTable + 3u * static_cast<std::uint32_t>(song);
    if (song < 0 || t + 3 > rom.size()) {
        err = "Lied " + std::to_string(song) + " außerhalb der Tabelle";
        return out;
    }
    const std::uint32_t p = rom[t] | rom[t + 1] << 8 | rom[t + 2] << 16;
    std::uint32_t f = file_offset(p >> 16, p);
    if (f + 2 > rom.size()) {
        err = "Ladeskript außerhalb der ROM";
        return out;
    }
    const std::uint32_t n = rom[f] | rom[f + 1] << 8;
    f += 2;
    if (f + 7 * n > rom.size()) {
        err = "Ladeskript außerhalb der ROM";
        return out;
    }
    for (std::uint32_t i = 0; i < n; ++i, f += 7) {
        UploadBlock b;
        b.len = static_cast<std::uint16_t>(rom[f] | rom[f + 1] << 8);
        b.src = rom[f + 2] | rom[f + 3] << 8 | rom[f + 4] << 16;
        b.dst = static_cast<std::uint16_t>(rom[f + 5] | rom[f + 6] << 8);
        out.push_back(b);
    }
    return out;
}

bool build_song_aram(const std::vector<std::uint8_t>& rom, int song, std::uint8_t* aram, std::string& err,
                     std::vector<bool>* written) {
    std::fill(aram, aram + 0x10000, std::uint8_t{0});
    if (written) written->assign(0x10000, false);
    if (kDriverRomOffset + kDriverSize > rom.size()) {
        err = "ROM zu kurz";
        return false;
    }
    auto put = [&](std::uint16_t dst, std::uint8_t v) {
        aram[dst] = v;
        if (written) (*written)[dst] = true;
    };
    for (std::uint32_t i = 0; i < kDriverSize; ++i)
        put(static_cast<std::uint16_t>(kDriverAram + i), rom[kDriverRomOffset + i]);
    for (int s : {0, song}) {
        const std::vector<UploadBlock> blocks = upload_script(rom, s, err);
        if (blocks.empty()) return false;
        for (const UploadBlock& b : blocks) {
            std::uint32_t bank = b.src >> 16, addr = b.src & 0xFFFF;
            for (std::uint32_t i = 0; i < b.len; ++i) {
                const std::uint32_t off = file_offset(bank, addr);
                if (off >= rom.size()) {
                    err = "Quelle außerhalb der ROM";
                    return false;
                }
                put(static_cast<std::uint16_t>(b.dst + i), rom[off]);
                if (++addr > 0xFFFF) {  // nächstes 32-KiB-Fenster
                    addr = 0x8000;
                    ++bank;
                }
            }
        }
    }
    return true;
}

}  // namespace evermore::audio

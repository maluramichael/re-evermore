#include "audio/song_data.h"

#include "core/bytes.h"

#include <algorithm>
#include <stdexcept>

namespace evermore::audio {

std::vector<UploadBlock> upload_script(const std::vector<std::uint8_t>& rom, int song, std::string& err) {
    std::vector<UploadBlock> out;
    const std::uint32_t t = kSongTable + 3u * static_cast<std::uint32_t>(song);
    if (song < 0 || t + 3 > rom.size()) {
        err = "Lied " + std::to_string(song) + " außerhalb der Tabelle";
        return out;
    }
    auto f = static_cast<std::uint32_t>(hirom_to_file(read_u24(rom, t)));
    if (f + 2 > rom.size()) {
        err = "Ladeskript außerhalb der ROM";
        return out;
    }
    const std::uint32_t n = read_u16(rom, f);
    f += 2;
    if (f + 7 * n > rom.size()) {
        err = "Ladeskript außerhalb der ROM";
        return out;
    }
    for (std::uint32_t i = 0; i < n; ++i, f += 7) {
        UploadBlock b;
        b.len = read_u16(rom, f);
        b.src = read_u24(rom, f + 2);
        b.dst = read_u16(rom, f + 5);
        out.push_back(b);
    }
    return out;
}

bool load_driver_image(const std::vector<std::uint8_t>& rom, std::uint8_t* aram, std::string& err,
                       std::vector<bool>* written) {
    if (kDriverRomOffset + kDriverSize > rom.size()) {
        err = "ROM zu kurz";
        return false;
    }
    std::copy_n(rom.begin() + kDriverRomOffset, kDriverSize, aram + kDriverAram);
    if (written) std::fill_n(written->begin() + kDriverAram, kDriverSize, true);
    return true;
}

bool copy_block(const std::vector<std::uint8_t>& rom, const UploadBlock& b, std::uint8_t* aram, std::string& err,
                std::vector<bool>* written) {
    std::uint32_t bank = b.src >> 16, addr = b.src & 0xFFFF;
    for (std::uint32_t i = 0; i < b.len; ++i) {
        const std::size_t off = hirom_to_file(bank << 16 | addr);
        if (off >= rom.size()) {
            err = "Quelle außerhalb der ROM";
            return false;
        }
        const auto dst = static_cast<std::uint16_t>(b.dst + i);
        aram[dst] = rom[off];
        if (written) (*written)[dst] = true;
        if (++addr > 0xFFFF) {  // next 32 KiB window
            addr = 0x8000;
            ++bank;
        }
    }
    return true;
}

bool build_song_aram(const std::vector<std::uint8_t>& rom, int song, std::uint8_t* aram, std::string& err,
                     std::vector<bool>* written) {
    std::fill(aram, aram + 0x10000, std::uint8_t{0});
    if (written) written->assign(0x10000, false);
    if (!load_driver_image(rom, aram, err, written)) return false;
    for (int s : {0, song}) {
        const std::vector<UploadBlock> blocks = upload_script(rom, s, err);
        if (blocks.empty()) return false;
        for (const UploadBlock& b : blocks)
            if (!copy_block(rom, b, aram, err, written)) return false;
    }
    return true;
}

SongBank extract_songs(const std::vector<std::uint8_t>& rom) {
    SongBank bank;
    std::string err;
    std::vector<std::uint8_t> aram(0x10000);
    if (!load_driver_image(rom, aram.data(), err)) throw std::runtime_error("Treiber-Abbild $81:80E0: " + err);
    bank.driver.assign(aram.begin() + kDriverAram, aram.begin() + kDriverAram + kDriverSize);
    if (kLoaderRomOffset + kLoaderSize > rom.size()) throw std::runtime_error("Lader $81:8014 außerhalb der ROM");
    bank.loader.assign(rom.begin() + kLoaderRomOffset, rom.begin() + kLoaderRomOffset + kLoaderSize);
    for (int song = 0; song < kSongCount; ++song) {
        const std::vector<UploadBlock> blocks = upload_script(rom, song, err);
        if (blocks.empty()) throw std::runtime_error("Ladeskript von Lied " + std::to_string(song) + ": " + err);
        std::vector<SongBank::Block> out;
        for (const UploadBlock& b : blocks) {
            if (!copy_block(rom, b, aram.data(), err)) {
                // Song 58: the script references sources past the end of the ROM ($F4:0609, $FF:0100 ...); the game
                // the game never loads it (not in the oracle runs). It is left empty rather than guessed.
                out.clear();
                break;
            }
            SongBank::Block& blk = out.emplace_back();
            blk.dst = b.dst;
            for (std::uint32_t i = 0; i < b.len; ++i) blk.data.push_back(aram[static_cast<std::uint16_t>(b.dst + i)]);
        }
        bank.songs.push_back(std::move(out));
    }
    return bank;
}

void SongBank::load_driver(std::uint8_t* aram) const {
    std::copy(driver.begin(), driver.end(), aram + kDriverAram);
    std::copy(loader.begin(), loader.end(), aram + kLoaderAram);
}

void SongBank::load_song(int song, std::uint8_t* aram) const {
    if (song < 0 || song >= static_cast<int>(songs.size())) return;
    for (const Block& b : songs[static_cast<std::size_t>(song)])
        for (std::size_t i = 0; i < b.data.size(); ++i) aram[static_cast<std::uint16_t>(b.dst + i)] = b.data[i];
}

bool SongBank::writes(int song, std::uint16_t address) const {
    if (song < 0 || song >= static_cast<int>(songs.size())) return false;
    const std::vector<Block>& blocks = songs[static_cast<std::size_t>(song)];
    return std::any_of(blocks.begin(), blocks.end(), [address](const Block& b) {
        return address >= b.dst && static_cast<std::size_t>(address - b.dst) < b.data.size();
    });
}

}  // namespace evermore::audio

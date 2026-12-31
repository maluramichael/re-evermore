#pragma once
// Assemble the audio RAM of a song from the ROM, just as the game loads it into the sound chip via the IPL loader
// (secret-of-evermore-re docs/audio.md, "Upload scripts"):
//   1. Driver image: file 0x0180E0, 6112 bytes to $0700 (driver tables: pitches, DSP registers,
//      jump tables; the code therein is never executed, audio/driver mirrors it),
//   2. Load script of song 0 (shared samples, sounds, sample table),
//   3. Load script of the song (samples, instruments, tracks).
// Load scripts: pointer table at file 0x019903 (3 bytes per song), per script a 16-bit counter and entries
// (length 16 bits, source 24-bit SNES address, destination 16 bits in audio RAM). The source proceeds in 32 KiB windows
// ($8000-$FFFF of a bank, then $8000 of the next bank).
// Verified only for the European version (driver and tables are arranged differently in the US version).
#include <cstdint>
#include <string>
#include <vector>

namespace evermore::audio {

constexpr std::uint32_t kDriverRomOffset = 0x0180E0;  // $81:80E0 (HiROM, Datei 0x0180E0)
constexpr std::uint32_t kDriverSize = 6112;
constexpr std::uint16_t kDriverAram = 0x0700;
constexpr std::uint32_t kSongTable = 0x019903;
// Driver loader (command $0E copies it to $0000): $81:8014, $61 bytes, loaded to $FE80 on power-on
// (compared against the Mesen2 dump at entry point 3).
constexpr std::uint32_t kLoaderRomOffset = 0x018014;
constexpr std::uint32_t kLoaderSize = 0x61;
constexpr std::uint16_t kLoaderAram = 0xFE80;  // $81:9903, 3 bytes per song
// Songs 0..70: entry 71 no longer points to the load scripts (banks $8A/$8B); another table starts there.
constexpr int kSongCount = 71;
constexpr std::uint16_t kEffectTable = 0x2070;  // sound RAM: address of each effect, $1EEE points here

struct UploadBlock {
    std::uint32_t src = 0;  // SNES-Adresse
    std::uint16_t dst = 0;  // sound RAM
    std::uint16_t len = 0;
};

// Entries of the load script of song n (empty on error, err describes it).
std::vector<UploadBlock> upload_script(const std::vector<std::uint8_t>& rom, int song, std::string& err);

// Driver image to $0700, or a block of a load script into the audio RAM; written (optional) marks the bytes.
bool load_driver_image(const std::vector<std::uint8_t>& rom, std::uint8_t* aram, std::string& err,
                       std::vector<bool>* written = nullptr);
bool copy_block(const std::vector<std::uint8_t>& rom, const UploadBlock& b, std::uint8_t* aram, std::string& err,
                std::vector<bool>* written = nullptr);

// All audio data, fetched once during extraction from the ROM: at runtime the engine no longer reads the ROM.
struct SongBank {
    struct Block {
        std::uint16_t dst = 0;           // Destination in the sound RAM
        std::vector<std::uint8_t> data;  // Content (assembled from the 32-KiB windows of the ROM)
    };
    std::vector<std::uint8_t> driver;       // Driver image for $0700
    std::vector<std::uint8_t> loader;       // Loader for $FE80
    std::vector<std::vector<Block>> songs;  // Per song, the blocks of its load script (empty: not loadable)

    // Write the driver image with the loader or song song into the sound RAM (like the game's IPL loader).
    void load_driver(std::uint8_t* aram) const;
    void load_song(int song, std::uint8_t* aram) const;
    // Does the upload of song write the byte at address of the sound RAM?
    bool writes(int song, std::uint16_t address) const;
};

// Throws std::runtime_error if the driver or script table is not in the ROM. A song whose script points to
// sources beyond the ROM remains empty.
SongBank extract_songs(const std::vector<std::uint8_t>& rom);

// Sound RAM (64 KiB) for song n: driver image, song 0, song n; everything else 0. written (optional) marks the
// geschriebenen Bytes.
bool build_song_aram(const std::vector<std::uint8_t>& rom, int song, std::uint8_t* aram, std::string& err,
                     std::vector<bool>* written = nullptr);

}  // namespace evermore::audio

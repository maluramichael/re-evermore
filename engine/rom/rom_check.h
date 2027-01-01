#pragma once
// Recognises the ROM version of Secret of Evermore by the SHA1 of the headerless file (HANDBUCH.md section 23).
// All six retail versions are known by name, only the English Europe version is accepted,
// for which all offsets are checked (docs/archiv/exploration.md, section 2). US follows early (decision of
// 05.12.2026). Engine, setup and tests use exactly this code.
#include <cstdint>
#include <string>
#include <vector>

namespace evermore {

struct KnownRom {
    const char* sha1 = "";           // SHA1 without 512-byte copier header, lower case
    const char* name = "";           // as in No-Intro, for example "Secret of Evermore (Europe)"
    bool supported = false;          // does the engine accept this version?
    const char* language = nullptr;  // delivers dialogues in this language (text/language.h)
};

// SHA1 of the English Europe version, the only one the engine accepts so far.
inline constexpr char kEuropeRomSha1[] = "ae17166919fdfdf26cc5771f83cfd19eaf71806c";

const std::vector<KnownRom>& known_roms();

enum class RomStatus {
    Missing,      // file is missing or not readable
    Unknown,      // readable, but no known SHA1
    Unsupported,  // known version, but not supported (yet)
    Supported,    // known and supported version
};

struct RomCheck {
    RomStatus status = RomStatus::Missing;
    std::string sha1;                // of the headerless data, empty for Missing
    std::string name;                // name of the known version, else empty
    bool copier_header = false;      // 512-byte header found and removed
    std::uint64_t size = 0;          // size of the file in bytes
    const char* language = nullptr;  // like KnownRom::language
};

// Removes a 512-byte copier header (size % 1024 == 512) and compares the SHA1 with known_roms().
RomCheck check_rom_bytes(const std::uint8_t* data, std::size_t size);
// Reads the whole file (a SNES ROM has a few MiB at most). Returns Missing if that fails.
RomCheck check_rom_file(const std::wstring& path);

// Like check_rom_file; if the version is supported or is usable as a language, the headerless
// ROM bytes are then in rom (else empty).
RomCheck load_rom(const std::wstring& path, std::vector<std::uint8_t>& rom);

// Short English text for UI, log and setup.
std::string describe(const RomCheck& c);
// Which version the file is, for the log: name or "unknown version", with the SHA1.
std::string identify(const RomCheck& c);
// The one message of a start that is refused: the file, why, which version works and what to do.
std::string rom_refusal(const RomCheck& c, const std::string& file);

}  // namespace evermore

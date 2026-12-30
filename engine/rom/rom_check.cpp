#include "rom/rom_check.h"

#include <filesystem>
#include <fstream>
#include <utility>

#include "core/sha1.h"

namespace evermore {

const std::vector<KnownRom>& known_roms() {
    // SHA1 aller Fassungen am 05.12.2026 an den eigenen ROMs geprüft (docs/archiv/exploration.md, Abschnitt 2).
    static const std::vector<KnownRom> roms = {
        {kEuropeRomSha1, "Secret of Evermore (Europe)", true},
        {"79e7738630fff5699217ef58ecc421bc8fcbcd89", "Secret of Evermore (USA)", false},
        {"5e5c2082526690d05f962c3ffbd7e080c681bfa4", "Secret of Evermore (Germany)", false, "german"},
        {"8a430c9d6a3dcef974252fe8d946a0d619bb1a61", "Secret of Evermore (France)", false, "french"},
        {"4363ce4b19e76261f9325ac9a0cce27d97490df2", "Secret of Evermore (Spain) (Rev 1)", false, "spanish"},
        {"c29fe997740bd9b54a07fba7b2b5442a49245aac", "Secret of Evermore (Spain) (Rev 2)", false, "spanish"},
    };
    return roms;
}

RomCheck check_rom_bytes(const std::uint8_t* data, std::size_t size) {
    RomCheck c;
    c.size = size;
    if (!data && size) return c;
    std::size_t skip = 0;
    if (size % 1024 == 512) {
        skip = 512;
        c.copier_header = true;
    }
    c.sha1 = sha1_hex(data + skip, size - skip);
    if (c.sha1.empty()) return c;  // CNG-Fehler: wie nicht lesbar behandeln
    c.status = RomStatus::Unknown;
    for (const KnownRom& r : known_roms()) {
        if (c.sha1 == r.sha1) {
            c.name = r.name;
            c.language = r.language;
            c.status = r.supported ? RomStatus::Supported : RomStatus::Unsupported;
            break;
        }
    }
    return c;
}

RomCheck check_rom_file(const std::wstring& path) {
    std::vector<std::uint8_t> unused;
    return load_rom(path, unused);
}

RomCheck load_rom(const std::wstring& path, std::vector<std::uint8_t>& rom) {
    rom.clear();
    RomCheck c;
    std::ifstream f(std::filesystem::path(path), std::ios::binary | std::ios::ate);
    if (!f) return c;
    const std::streamoff size = f.tellg();
    // Größer als 16 MiB ist keine SNES-ROM; das schützt vor versehentlich gewählten großen Dateien.
    if (size < 0 || size > (16 << 20)) {
        c.size = size < 0 ? 0 : static_cast<std::uint64_t>(size);
        if (c.size) c.status = RomStatus::Unknown;
        return c;
    }
    std::vector<std::uint8_t> data(static_cast<std::size_t>(size));
    f.seekg(0);
    const bool ok = data.empty() || static_cast<bool>(f.read(reinterpret_cast<char*>(data.data()), size));
    if (!ok) return c;
    c = check_rom_bytes(data.data(), data.size());
    if (c.status == RomStatus::Supported || c.language) {
        if (c.copier_header) data.erase(data.begin(), data.begin() + 512);
        rom = std::move(data);
    }
    return c;
}

std::string describe(const RomCheck& c) {
    switch (c.status) {
        case RomStatus::Missing:
            return "ROM file not found or not readable.";
        case RomStatus::Unknown:
            return "Unknown ROM (SHA1 " + (c.sha1.empty() ? std::string("not computed") : c.sha1) +
                   "). re-evermore needs Secret of Evermore (Europe).";
        case RomStatus::Unsupported:
            return c.name + " is not supported yet. re-evermore needs Secret of Evermore (Europe).";
        case RomStatus::Supported:
            return c.name + (c.copier_header ? " (copier header ignored)" : "") + ", supported.";
    }
    return {};
}

std::string identify(const RomCheck& c) {
    if (c.status == RomStatus::Missing) return "not found or not readable";
    return (c.name.empty() ? std::string("unknown version") : c.name) + (c.copier_header ? " (copier header)" : "") +
           ", SHA1 " + c.sha1;
}

std::string rom_refusal(const RomCheck& c, const std::string& file) {
    std::string text = file + ": " + describe(c);
    if (c.status == RomStatus::Missing) text += " re-evermore needs Secret of Evermore (Europe).";
    return text + " Choose that ROM in the launcher or start with -rom <file>.";
}

}  // namespace evermore

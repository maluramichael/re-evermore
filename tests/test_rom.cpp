// ROM-Prüfung (engine/rom/rom_check): synthetisch ohne ROM, dazu die echten Fassungen, wenn sie da sind.
#include <windows.h>

#include <cstdio>
#include <set>
#include <string>
#include <vector>

#include "check.h"
#include "core/sha1.h"
#include "rom/rom_check.h"

using namespace evermore;
using evermore::test::check;

namespace {

std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(static_cast<size_t>(n > 0 ? n - 1 : 0), L'\0');
    if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
    return w;
}

std::vector<std::uint8_t> read_all(const std::string& path) {
    std::vector<std::uint8_t> data;
    FILE* f = nullptr;
    if (_wfopen_s(&f, widen(path).c_str(), L"rb") || !f) return data;
    std::fseek(f, 0, SEEK_END);
    data.resize(static_cast<size_t>(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    const size_t got = std::fread(data.data(), 1, data.size(), f);
    std::fclose(f);
    data.resize(got);
    return data;
}

}  // namespace

EVERMORE_TEST(rom_known_table) {
    const auto& roms = known_roms();
    check(roms.size() == 6, "sechs Verkaufsfassungen bekannt");
    int supported = 0;
    std::set<std::string> hashes;
    for (const KnownRom& r : roms) {
        supported += r.supported ? 1 : 0;
        hashes.insert(r.sha1);
        check(std::string(r.sha1).size() == 40, std::string("SHA1 mit 40 Zeichen: ") + r.name);
    }
    check(hashes.size() == roms.size(), "keine Fassung doppelt");
    check(supported == 1, "genau eine Fassung angenommen");
    check(roms[0].supported && std::string(roms[0].name) == "Secret of Evermore (Europe)", "angenommen ist Europa");
}

EVERMORE_TEST(rom_check_synthetic) {
    std::vector<std::uint8_t> data(2048);
    for (size_t i = 0; i < data.size(); ++i) data[i] = static_cast<std::uint8_t>(i * 7);
    const RomCheck plain = check_rom_bytes(data.data(), data.size());
    check(plain.status == RomStatus::Unknown, "unbekannte Daten: Unknown");
    check(!plain.copier_header, "2048 Byte: kein Kopierkopf");
    check(plain.sha1 == sha1_hex(data.data(), data.size()), "SHA1 über die ganze Datei");
    check(describe(plain).find(plain.sha1) != std::string::npos, "Text nennt den Hash");

    // Größe % 1024 == 512: die ersten 512 Byte sind ein Kopierkopf und zählen nicht.
    std::vector<std::uint8_t> headed(512, 0xEE);
    headed.insert(headed.end(), data.begin(), data.end());
    const RomCheck h = check_rom_bytes(headed.data(), headed.size());
    check(h.copier_header, "2560 Byte: Kopierkopf erkannt");
    check(h.sha1 == plain.sha1, "SHA1 ohne Kopierkopf gleich");
    check(h.size == headed.size(), "Größe der Datei mit Kopf");

    const RomCheck missing = check_rom_file(L"Z:\\does\\not\\exist.sfc");
    check(missing.status == RomStatus::Missing && missing.sha1.empty(), "fehlende Datei: Missing");
}

EVERMORE_TEST(rom_check_tempfile) {
    // Über eine echte Datei: Lesen, Kopf und Ergebnis wie bei check_rom_bytes.
    wchar_t dir[MAX_PATH], path[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    GetTempFileNameW(dir, L"evr", 0, path);
    std::vector<std::uint8_t> data(1024 + 512, 0x42);
    FILE* f = nullptr;
    _wfopen_s(&f, path, L"wb");
    check(f != nullptr, "Testdatei angelegt");
    if (!f) return;
    std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
    const RomCheck c = check_rom_file(path);
    check(c.status == RomStatus::Unknown, "Testdatei: Unknown");
    check(c.copier_header, "Testdatei: Kopierkopf");
    check(c.sha1 == sha1_hex(data.data() + 512, 1024), "Testdatei: SHA1 ohne Kopf");
    DeleteFileW(path);
}

EVERMORE_TEST_DATA(rom_check_real_releases) {
    // Jede vorhandene Fassung unter .local/roms wird mit Namen erkannt, nur Europa angenommen.
    int found = 0;
    for (const KnownRom& r : known_roms()) {
        const std::string path = rom_dir + "/" + r.name + ".sfc";
        if (GetFileAttributesW(widen(path).c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        ++found;
        const RomCheck c = check_rom_file(widen(path));
        check(c.name == r.name, std::string("erkannt: ") + r.name);
        check(c.status == (r.supported ? RomStatus::Supported : RomStatus::Unsupported),
              std::string(r.supported ? "angenommen: " : "abgelehnt: ") + r.name);
        check(!c.copier_header && c.size == 3u * 1024 * 1024, std::string("3 MiB ohne Kopf: ") + r.name);
    }
    check(found >= 1, "mindestens die Europa-Fassung vorhanden (" + std::to_string(found) + " gefunden)");

    // Dieselbe ROM mit vorangestelltem Kopierkopf wird weiter erkannt.
    std::vector<std::uint8_t> eu = read_all(rom_dir + "/Secret of Evermore (Europe).sfc");
    std::vector<std::uint8_t> headed(512, 0);
    headed.insert(headed.end(), eu.begin(), eu.end());
    const RomCheck h = check_rom_bytes(headed.data(), headed.size());
    check(h.status == RomStatus::Supported && h.copier_header, "Europa mit Kopierkopf angenommen");
}

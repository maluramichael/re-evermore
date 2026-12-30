#pragma once
// Erkennt die ROM-Fassung von Secret of Evermore am SHA1 der kopflosen Datei (HANDBUCH.md Abschnitt 23).
// Alle sechs Verkaufsfassungen sind mit Namen bekannt, angenommen wird nur die englische Europa-Fassung,
// für die alle Offsets geprüft sind (docs/archiv/exploration.md, Abschnitt 2). US folgt früh (Entscheidung
// 05.12.2026). Engine, Setup und Tests benutzen genau diesen Code.
#include <cstdint>
#include <string>
#include <vector>

namespace evermore {

struct KnownRom {
    const char* sha1 = "";           // SHA1 ohne 512-Byte-Kopierkopf, kleingeschrieben
    const char* name = "";           // wie in No-Intro, z. B. "Secret of Evermore (Europe)"
    bool supported = false;          // nimmt die Engine diese Fassung an?
    const char* language = nullptr;  // liefert Dialoge in dieser Sprache (text/language.h)
};

// SHA1 der englischen Europa-Fassung, der einzigen, die die Engine bisher annimmt.
inline constexpr char kEuropeRomSha1[] = "ae17166919fdfdf26cc5771f83cfd19eaf71806c";

const std::vector<KnownRom>& known_roms();

enum class RomStatus {
    Missing,      // Datei fehlt oder ist nicht lesbar
    Unknown,      // lesbar, aber kein bekannter SHA1
    Unsupported,  // bekannte Fassung, aber (noch) nicht unterstützt
    Supported,    // bekannte und unterstützte Fassung
};

struct RomCheck {
    RomStatus status = RomStatus::Missing;
    std::string sha1;                // der kopflosen Daten, leer bei Missing
    std::string name;                // Name der bekannten Fassung, sonst leer
    bool copier_header = false;      // 512-Byte-Kopf gefunden und abgezogen
    std::uint64_t size = 0;          // Größe der Datei in Byte
    const char* language = nullptr;  // wie KnownRom::language
};

// Zieht einen 512-Byte-Kopierkopf ab (Größe % 1024 == 512) und vergleicht den SHA1 mit known_roms().
RomCheck check_rom_bytes(const std::uint8_t* data, std::size_t size);
// Liest die Datei ganz (eine SNES-ROM hat höchstens einige MiB). Liefert Missing, wenn das nicht geht.
RomCheck check_rom_file(const std::wstring& path);

// Wie check_rom_file; ist die Fassung unterstützt oder taugt sie als Sprache, liegen danach die kopflosen
// ROM-Bytes in rom (sonst leer).
RomCheck load_rom(const std::wstring& path, std::vector<std::uint8_t>& rom);

// Kurzer englischer Text für Oberfläche, Log und Setup.
std::string describe(const RomCheck& c);
// Which version the file is, for the log: name or "unknown version", with the SHA1.
std::string identify(const RomCheck& c);
// The one message of a start that is refused: the file, why, which version works and what to do.
std::string rom_refusal(const RomCheck& c, const std::string& file);

}  // namespace evermore

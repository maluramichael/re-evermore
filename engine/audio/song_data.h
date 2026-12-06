#pragma once
// Ton-RAM eines Liedes aus der ROM zusammensetzen, so wie das Spiel es über den IPL-Lader in den Tonchip lädt
// (secret-of-evermore-re docs/audio.md, "Upload scripts"):
//   1. Treiber-Abbild: Datei 0x0180E0, 6112 Byte nach $0700 (Tabellen des Treibers: Tonhöhen, DSP-Register,
//      Sprungtabellen; der Code darin wird nie ausgeführt, audio/driver bildet ihn nach),
//   2. Ladeskript von Lied 0 (gemeinsame Samples, Klänge, Sample-Tabelle),
//   3. Ladeskript des Liedes (Samples, Instrumente, Spuren).
// Ladeskripte: Zeigertabelle bei Datei 0x019903 (3 Byte je Lied), je Skript ein 16-Bit-Zähler und Einträge
// (Länge 16 Bit, Quelle 24 Bit SNES-Adresse, Ziel 16 Bit im Ton-RAM). Die Quelle läuft in 32-KiB-Fenstern
// ($8000-$FFFF einer Bank, danach $8000 der nächsten Bank).
// Nur für die Europa-Fassung geprüft (Treiber und Tabellen liegen in der US-Fassung anders).
#include <cstdint>
#include <string>
#include <vector>

namespace evermore::audio {

constexpr std::uint32_t kDriverRomOffset = 0x0180E0;
constexpr std::uint32_t kDriverSize = 6112;
constexpr std::uint16_t kDriverAram = 0x0700;
constexpr std::uint32_t kSongTable = 0x019903;

struct UploadBlock {
    std::uint32_t src = 0;  // SNES-Adresse
    std::uint16_t dst = 0;  // Ton-RAM
    std::uint16_t len = 0;
};

// Einträge des Ladeskripts von Lied n (leer bei Fehler, err beschreibt ihn).
std::vector<UploadBlock> upload_script(const std::vector<std::uint8_t>& rom, int song, std::string& err);

// Ton-RAM (64 KiB) für Lied n: Treiber-Abbild, Lied 0, Lied n; alles andere 0. written (optional) markiert die
// geschriebenen Bytes.
bool build_song_aram(const std::vector<std::uint8_t>& rom, int song, std::uint8_t* aram, std::string& err,
                     std::vector<bool>* written = nullptr);

}  // namespace evermore::audio

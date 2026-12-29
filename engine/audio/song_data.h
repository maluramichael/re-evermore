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

constexpr std::uint32_t kDriverRomOffset = 0x0180E0;  // $81:80E0 (HiROM, Datei 0x0180E0)
constexpr std::uint32_t kDriverSize = 6112;
constexpr std::uint16_t kDriverAram = 0x0700;
constexpr std::uint32_t kSongTable = 0x019903;
// Lader des Treibers (Kommando $0E kopiert ihn nach $0000): $81:8014, $61 Byte, beim Einschalten nach $FE80 geladen
// (gegen den Mesen2-Abzug bei Einsprung 3 verglichen).
constexpr std::uint32_t kLoaderRomOffset = 0x018014;
constexpr std::uint32_t kLoaderSize = 0x61;
constexpr std::uint16_t kLoaderAram = 0xFE80;  // $81:9903, 3 Byte je Lied
// Lieder 0..70: Eintrag 71 zeigt nicht mehr in die Ladeskripte (Bänke $8A/$8B), dort beginnt eine andere Tabelle.
constexpr int kSongCount = 71;
constexpr std::uint16_t kEffectTable = 0x2070;  // sound RAM: address of each effect, $1EEE points here

struct UploadBlock {
    std::uint32_t src = 0;  // SNES-Adresse
    std::uint16_t dst = 0;  // Ton-RAM
    std::uint16_t len = 0;
};

// Einträge des Ladeskripts von Lied n (leer bei Fehler, err beschreibt ihn).
std::vector<UploadBlock> upload_script(const std::vector<std::uint8_t>& rom, int song, std::string& err);

// Treiber-Abbild nach $0700 bzw. ein Block eines Ladeskripts ins Ton-RAM; written (optional) markiert die Bytes.
bool load_driver_image(const std::vector<std::uint8_t>& rom, std::uint8_t* aram, std::string& err,
                       std::vector<bool>* written = nullptr);
bool copy_block(const std::vector<std::uint8_t>& rom, const UploadBlock& b, std::uint8_t* aram, std::string& err,
                std::vector<bool>* written = nullptr);

// Alle Tondaten, einmal bei der Extraktion aus der ROM geholt: zur Laufzeit liest die Engine die ROM nicht mehr.
struct SongBank {
    struct Block {
        std::uint16_t dst = 0;           // Ziel im Ton-RAM
        std::vector<std::uint8_t> data;  // Inhalt (aus den 32-KiB-Fenstern der ROM zusammengesetzt)
    };
    std::vector<std::uint8_t> driver;       // Treiber-Abbild für $0700
    std::vector<std::uint8_t> loader;       // Lader für $FE80
    std::vector<std::vector<Block>> songs;  // je Lied die Blöcke seines Ladeskripts (leer: nicht ladbar)

    // Treiber-Abbild samt Lader bzw. Lied song ins Ton-RAM schreiben (wie der IPL-Lader des Spiels).
    void load_driver(std::uint8_t* aram) const;
    void load_song(int song, std::uint8_t* aram) const;
    // Does the upload of song write the byte at address of the sound RAM?
    bool writes(int song, std::uint16_t address) const;
};

// Wirft std::runtime_error, wenn Treiber oder Skripttabelle nicht in der ROM liegen. Ein Lied, dessen Skript auf
// Quellen hinter der ROM zeigt, bleibt leer.
SongBank extract_songs(const std::vector<std::uint8_t>& rom);

// Ton-RAM (64 KiB) für Lied n: Treiber-Abbild, Lied 0, Lied n; alles andere 0. written (optional) markiert die
// geschriebenen Bytes.
bool build_song_aram(const std::vector<std::uint8_t>& rom, int song, std::uint8_t* aram, std::string& err,
                     std::vector<bool>* written = nullptr);

}  // namespace evermore::audio

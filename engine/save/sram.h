#pragma once
// Spielstände: die 8 KiB Batterie-RAM ($30:6000-$30:7FFF) der Europa-ROM, gleich der .srm-Datei von Emulatoren.
// Herleitung am Spielcode (secret-of-evermore-re docs/save.md, soe/save.py):
//   $306000   Klangoption 0/1: Select im Optionsmenü schaltet um ($8D9E5C), geht als Befehl $16 mit Y aus
//             $C5:0008 an den Tontreiber ($808C2E); ist kein Platz gültig, setzt der Start 1 ($808B87)
//   $306001   zuletzt benutzter Platz * 2 (Laden $8DCB9E, Speichern $8DD125, gelesen beim Start $808B6C)
//   Plätze    vier, Anfang aus der Tabelle $C5:0000: $6002, $6333, $6664, $6995, je 0x331 Byte
//   Platz     +0 Prüfsumme (u16), +2 815 Byte Daten; geschrieben von $8DAF89, gelesen von $8DB2B1
//   gültig    Prüfsumme stimmt ($8DC663 prüft alle vier, Bit n je gültigem Platz); ein leerer Platz (lauter
//             Nullen) hat die Summe $C5BF, ist also ungültig
//
// Die Daten eines Platzes bleiben hier ein Byteblock: was in welchem Feld steht, listet soe/save.py FIELDS (Quelle
// im WRAM je Feld, gegen einen vom Spiel geschriebenen Stand geprüft). Benannt sind nur die drei Zeichenketten.
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"

namespace evermore {

constexpr std::size_t kSramSize = 0x2000;
constexpr int kSaveSlots = 4;
constexpr std::size_t kSlotSize = 0x331;
constexpr std::size_t kSlotData = 0x32F;  // Bytes hinter der Prüfsumme (LDY #$032F bei $8DB220 und $8DC677)
constexpr std::array<std::size_t, kSaveSlots> kSlotOffset = {0x0002, 0x0333, 0x0664, 0x0995};

// $8DB22F: A = $16FF; je Byte ein 16-Bit-ASL (nicht vor dem ersten), dann ein 8-Bit-ADC mit dem Übertrag des ASL.
std::uint16_t save_checksum(Bytes data);

struct SavedPosition {
    std::uint16_t x = 0, y = 0;
};
using SavedPartyPosition = std::array<SavedPosition, 2>;

struct SaveSlot {
    std::array<std::uint8_t, kSlotData> data{};
    std::optional<SavedPartyPosition> position;

    // Zeichenketten im Platz (Offsets ab Platzanfang 0x002, 0x026, 0x04A, je 0x24 Byte Raum). Kopiert werden sie
    // mit $80B148 bis einschließlich der 0, dahinter bleibt stehen, was vorher da war.
    std::vector<std::uint8_t> location() const { return text(0x002); }  // Ort, vom Speichermenü übergeben
    std::vector<std::uint8_t> boy() const { return text(0x026); }       // $7E:2210
    std::vector<std::uint8_t> dog() const { return text(0x04A); }       // $7E:2234
    // Zahlen im Platz, Offset ab Platzanfang wie in docs/save.md (little endian).
    std::uint32_t u8(std::size_t slot_offset) const { return data[slot_offset - 2]; }
    std::uint32_t u16(std::size_t slot_offset) const { return u8(slot_offset) | u8(slot_offset + 1) << 8; }
    std::uint32_t u24(std::size_t slot_offset) const { return u16(slot_offset) | u8(slot_offset + 2) << 16; }
    // Wirft, wenn der Text samt 0 nicht in die 0x24 Byte passt.
    void set_location(const std::vector<std::uint8_t>& s) { set_text(0x002, s); }
    void set_boy(const std::vector<std::uint8_t>& s) { set_text(0x026, s); }
    void set_dog(const std::vector<std::uint8_t>& s) { set_text(0x04A, s); }

private:
    std::vector<std::uint8_t> text(std::size_t slot_offset) const;
    void set_text(std::size_t slot_offset, const std::vector<std::uint8_t>& s);
};

struct Sram {
    std::array<std::uint8_t, kSramSize> bytes{};

    std::uint8_t sound_option() const { return bytes[0]; }
    void set_sound_option(std::uint8_t v) { bytes[0] = v; }
    int last_slot() const { return (bytes[1] & 7) >> 1; }  // wie $808B6C: AND #7, als Index /2
    void set_last_slot(int k) { bytes[1] = static_cast<std::uint8_t>(k * 2); }

    std::uint16_t stored_checksum(int k) const;
    bool slot_valid(int k) const;
    SaveSlot slot(int k) const;
    // Schreibt die Daten und die Prüfsumme wie $8DAF89 (Daten) und $8DB21E-$8DB229 (Summe).
    void put_slot(int k, const SaveSlot& s);
};

// $8DAF89: den Platz aus dem Arbeitsspeicher füllen (Feldliste wie soe/save.py FIELDS). location: Ort mit 0. Was in
// den drei Texten hinter der 0 stand, bleibt.
void capture_slot(SaveSlot& slot, Bytes wram, const std::vector<std::uint8_t>& location);
// Der Spielstand zurück in den Spielzustand (WRAM, 128 KiB), wie das Laden: Felder und Namen, nicht der Ort.
void restore_slot(const SaveSlot& slot, evermore::span<std::uint8_t> wram);

// .srm-Datei lesen und schreiben (genau 8 KiB). load_sram wirft, wenn die Datei fehlt oder eine andere Größe hat.
Sram load_sram(const std::filesystem::path& path);
void save_sram(const std::filesystem::path& path, const Sram& sram);

}  // namespace evermore

#pragma once
// Eine Karte (Raum) von Secret of Evermore, aus der Europa-ROM in eigene Daten umgesetzt (Extraktion).
// Format: Raum-Blob nach r-bin/everscript-vscode docs/map-format/room-reference.md (MIT, US-ROM), gegen die
// Europa-ROM und Mesen2-Dumps geprüft (secret-of-evermore-re soe/room.py). Nach read_room braucht nichts mehr
// die ROM: Zeichen, Paletten, Raster und Stempel liegen fertig dekodiert in Room.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "codec/codecs.h"

namespace evermore {

// Europa-Adressen (Dateioffsets), gefunden über dieselben Leseroutinen wie in der US-ROM.
constexpr std::size_t kRoomPointerTable = 0x20FDE4;  // $E0FDE4, 4 Byte je Raum: 00 lo mid bank
constexpr int kRoomCount = 127;
constexpr std::size_t kTilePointerTable = 0x2F0000;  // $EF0000 (US $EE0000), 3 Byte je Grafik
constexpr int kTileCount = 6708;
constexpr std::size_t kPaletteBase = 0x1DC323;       // $9D:C323 + 32 * Familie (US $9C:C322), Lader $90D070

struct Stamp {
    std::uint16_t bg1 = 0;        // Kachelwort der vorderen Ebene (Baumkronen, Dachkanten)
    std::uint16_t bg2 = 0;        // Kachelwort des Bodens
    std::uint16_t collision = 0;  // Kollisionswort
};

struct Room {
    int index = 0;
    int width = 0;   // in 16x16-Zellen
    int height = 0;
    std::vector<std::uint16_t> families;            // Palettenfamilien, BG-Paletten 1-7 sind die ersten sieben
    std::vector<std::uint16_t> graphics;            // Grafik-IDs je Slot: Block 1, dann Bild 0 jedes Animationskanals
    std::vector<std::uint16_t> grid;                // w*h Stempel-IDs (base + 8 * index)
    std::vector<Stamp> stamps;
    std::vector<std::uint8_t> chars;                // BG-Zeichen wie im VRAM ab $4000: 1024 Kacheln zu 32 Byte (4bpp)
    std::array<std::array<std::uint16_t, 16>, 8> cgram{};  // Zeile 0 (HUD) bleibt 0, Zeilen 1-7 aus den Familien

    const Stamp& stamp_at(int cell) const;
};

std::size_t room_offset(Bytes rom, int index);
// Liest und dekodiert Raum index (0 bis 126). Ausnahme bei kaputten Daten.
Room read_room(Bytes rom, int index);
// CHR-Index der oberen linken 8x8-Kachel eines Grafikslots (room-reference.md Abschnitt 5).
int slot_chr(int slot);

}  // namespace evermore

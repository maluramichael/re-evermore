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
constexpr int kCathedralRoom = 16;                   // Kathedrale: Vorgabekarte von Engine (-room) und Launcher
constexpr std::size_t kTilePointerTable = 0x2F0000;  // $EF0000 (US $EE0000), 3 Byte je Grafik
constexpr int kTileCount = 6708;
constexpr std::size_t kPaletteBase = 0x1DC323;  // $9D:C323 + 32 * Familie (US $9C:C322), Lader $90D070
// BG-Paletten 1-7 kommen aus den ersten sieben Familien; der Lader lädt auch die weiteren hoch ($90D043).
constexpr std::size_t kRoomBgFamilies = 7;

struct Stamp {
    std::uint16_t bg1 = 0;        // Kachelwort der vorderen Ebene (Baumkronen, Dachkanten)
    std::uint16_t bg2 = 0;        // Kachelwort des Bodens
    std::uint16_t collision = 0;  // Kollisionswort
};

// Abschnitt 2, Kachelanimation: je Kanal eine Bildfolge, die der Spielcode ($90A1B9) in den Grafikslot
// anim_first_slot + Kanal lädt. Ein Bild steht ticks Spielbilder lang; die Grafik kopiert das Spiel roh (128 Byte
// ab Tabelleneintrag + 1, vier 8x8-Zeichen in Quadrantenfolge).
struct AnimFrame {
    std::uint8_t ticks = 0;
    std::uint16_t graphic = 0;
    std::array<std::uint8_t, 128> chars{};
};
struct AnimChannel {
    std::uint8_t group = 0;  // Byte 0 des Eintrags: Skripte schalten Kanäle über diese Nummer
    std::vector<AnimFrame> frames;
};

// Farbzyklus aus dem Raum (3 Byte, Lader $9090A2, Registrierung $90D532): Palettenzeile row (Bit 4-6 von Byte 0),
// erste Farbe row*16 + (Byte 0 & 15) + 1, length Farben, alle |speed| Bilder um eine Farbe weiter, Richtung nach
// dem Vorzeichen.
struct PaletteCycle {
    std::uint8_t b0 = 0, length = 0;
    std::int8_t speed = 0;
};

// Abschnitt 3, Objekte (Türen und andere Zellen, die Skripte umstellen; Lader $909125, docs/maps.md in
// secret-of-evermore-re). Ein Objekt hat die Zustände 0 bis steps.size(); Schritt s schaltet zwischen Zustand s und
// s+1, indem er die Zeiger der betroffenen Zellen mit den Werten aus cells per XOR ändert.
struct ObjectStep {
    std::uint8_t delay = 0;     // Bilder bis zum nächsten Schritt einer laufenden Umstellung ($90A421)
    int col = 0, row = 0;       // Zelle oben links
    int width = 0, height = 0;  // Rechteck in Zellen; der Stempel geht es zeilenweise ab
    struct Cell {
        int dx = 0, dy = 0;
        std::uint16_t xor_value = 0;
    };
    std::vector<Cell> cells;  // nur Zellen mit gesetztem Maskenbit, zeilenweise
};
struct RoomObject {
    std::vector<ObjectStep> steps;
};

// Liste von Auslösern im Raum-Blob (Rechteck y0, x0, y1, x1 und Skriptnummer, 6 Byte je Eintrag): SNES-Adresse des
// ersten Eintrags (wie der Lader sie nach $1066/$106B legt) und Länge in Byte.
struct TriggerList {
    std::uint32_t address = 0;
    int bytes = 0;
};

struct Room {
    int index = 0;
    std::array<std::uint8_t, 13> header{};  // +4 TM, +5 TS, +6 CGADSUB, +7 CGWSEL, +8 Scrollart ($7E241F)
    std::vector<PaletteCycle> cycles;
    std::vector<AnimChannel> anims;
    int anim_first_slot = 0;  // Slot des ersten Animationskanals (= Zahl der Grafiken aus Block 1)
    int width = 0;            // in 16x16-Zellen
    int height = 0;
    TriggerList step_triggers;            // Trittauslöser ($1064/$1066)
    TriggerList button_triggers;          // Knopfauslöser, B vor der Zelle ($1069/$106B)
    std::vector<std::uint16_t> families;  // Palettenfamilien, BG-Paletten 1-7 sind die ersten sieben
    std::vector<std::array<std::uint16_t, 16>> family_colors;  // of every family, also those after the seventh
    std::vector<std::uint16_t> graphics;  // Grafik-IDs je Slot: Block 1, dann Bild 0 jedes Animationskanals
    std::vector<std::uint16_t> grid;      // w*h Stempel-IDs (base + 8 * index)
    std::vector<Stamp> stamps;
    std::vector<RoomObject> objects;
    std::vector<std::uint8_t> chars;  // BG-Zeichen wie im VRAM ab $4000: 1024 Kacheln zu 32 Byte (4bpp)
    // Block 3 entpackt (Stempelscheiben BG1, BG2, Kollision). Der Lader entpackt ihn über den LZSS-Ring $7FA000
    // und legt ihn als Zwischenspeicher ins VRAM ab $4000, bevor die Zeichen der Slots darüber kommen ($9091E2).
    std::vector<std::uint8_t> planar;
    std::array<std::array<std::uint16_t, 16>, 8> cgram{};  // Zeile 0 (HUD) bleibt 0, Zeilen 1-7 aus den Familien

    const Stamp& stamp_at(int cell) const;
};

std::size_t room_offset(Bytes rom, int index);
// Liest und dekodiert Raum index (0 bis 126). Ausnahme bei kaputten Daten.
Room read_room(Bytes rom, int index);
// CHR-Index der oberen linken 8x8-Kachel eines Grafikslots (room-reference.md Abschnitt 5).
int slot_chr(int slot);

}  // namespace evermore

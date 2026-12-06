#pragma once
// Kartenbild einer Szene so, wie der Kartenlader und die Hauptschleife es ins VRAM bringen (Titelszene, Karte 97).
//
// Nachgebaut sind (Herleitung: secret-of-evermore-re/docs/title.md):
//   - Bank $7F nach dem Laden: Zeigertabelle, 8-Byte-Datensätze, vorbelegter Leerplatz, Ringpuffer des LZSS-Entpackers
//     mit den Grafik-IDs der Animationskanäle am Anfang, Grafikliste ab $C300. Das Nachladen liest Zellen außerhalb der
//     Karte aus genau diesem Speicher.
//   - Tilemap-Füllung beim Kartenstart ($909380): Tilemap löschen, 17 x 15 Zellen ab der Kamera.
//   - Nachladen beim Scrollen ($9098FF): bei neuer Zeile 17 Einträge in einen 32-Wort-Ringpuffer ($097A BG1, $09BA BG2),
//     bei neuer Spalte 15 Einträge in $08FA/$093A, dann der ganze Puffer als Tilemap-Zeile oder -Spalte.
//   - Kachelanimation ($90A1B9): Zähler je Kanal, höchstens 10 Uploads je Takt, Blöcke roh aus der ROM.
#include <array>
#include <cstdint>
#include <vector>

#include "codec/codecs.h"
#include "gfx/ppu.h"
#include "scene/field_snes.h"
#include "world/room.h"

namespace evermore {

struct MapAnimFrame {
    std::uint8_t ticks = 0;
    std::uint16_t graphic = 0;
};

// Raumdaten, die das Kartenbild braucht, einmal aus der ROM gelesen.
struct MapScreenData {
    Room room;
    std::vector<std::uint8_t> planar;                       // Block 3 entpackt (BG1-, BG2-, Kollisionsscheibe)
    std::vector<std::vector<MapAnimFrame>> channels;        // Abschnitt 2: Bildlisten der Animationskanäle
    std::vector<std::array<std::uint8_t, 128>> anim_blocks; // Rohblöcke je Kanal und Bild, in channels-Reihenfolge
    std::vector<std::vector<int>> anim_block_index;         // [Kanal][Bild] -> Index in anim_blocks
};

MapScreenData extract_map_screen(Bytes rom, int room_index);

class MapScreen {
public:
    explicit MapScreen(const MapScreenData& data);

    // Grafik nach VRAM $4000: erst die entpackten Stempeldaten (der Lader nutzt VRAM als Zwischenspeicher, $9091E2),
    // dann die 16x16-Blöcke aller Slots. Was dazwischen frei bleibt, behält den alten Inhalt.
    void upload_graphics(PpuState& ppu) const;
    // $909380: Tilemap einer Ebene (bg 0 = BG1 bei Wort $0000, 1 = BG2 bei Wort $0400) löschen und füllen.
    void fill(PpuState& ppu, int bg, std::uint16_t hofs, std::uint16_t vofs) const;
    // Merkt sich die Startzelle für das Nachladen (Teil von $909380).
    void start_stream(std::uint16_t hofs, std::uint16_t vofs);
    // $90A1B9, ein Takt.
    void tick_animation(PpuState& ppu);
    // $9098FF, ein Takt: BG1 und BG2 haben hier denselben Scroll.
    void stream(PpuState& ppu, std::uint16_t hofs, std::uint16_t vofs);
    // Bank $7F (64 KiB) wie nach dem Laden, z. B. für den BG3-Puffer ab $C800.
    const std::vector<std::uint8_t>& bank7f() const { return bank7f_; }
    // Was die nächste Karte von hier erbt (engine/scene/field): Bank $7F und die Streaming-Puffer.
    FieldCarry carry() const;

private:
    std::uint16_t bank_word(std::uint32_t addr) const;
    std::uint16_t cell_word(std::uint32_t x, int bg) const;

    const MapScreenData& d_;
    std::vector<std::uint8_t> bank7f_ = std::vector<std::uint8_t>(0x10000);
    std::array<std::uint8_t, 0x40> rowbuf_[2]{}, colbuf_[2]{};
    int col_[2] = {0, 0}, row_[2] = {0, 0};
    std::vector<std::uint8_t> timer_, frame_;
    int first_anim_slot_ = 0;
};

}  // namespace evermore

#pragma once
// OBJ-Paletten (CGRAM-Zeilen 8 bis 15): Zustand mit Bedeutung ist, welche Palette der ROM in welcher Zeile liegt;
// die SNES-Ausgabe schreibt sie wie das Spiel ($90CF5D): Farben 1 bis 15 aus $90:ptr+2, Farbe 0 nie. Im
// erzwungenen Austasten geht die Palette sofort per DMA ins CGRAM, sonst in die CGRAM-Warteschlange ($7E1294),
// die der NMI leert, solange $0F3E frei ist ($808393). Andere Teile des Spiels (Blitze, Überblendungen) schreiben
// dieselben Zeilen über cgram.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "gfx/ppu.h"
#include "sprite/sprite_rom.h"
#include "world/room.h"

namespace evermore {

class ObjPaletteSnes {
public:
    static constexpr int kFirstColor = 128;  // erste OBJ-Farbe im CGRAM
    static constexpr int kRowColors = 16;
    // Erste Farbe, die eine Palette in Zeile row (0 bis 7) füllt: Farbe 1, Farbe 0 bleibt ($90CFFE).
    static constexpr int row_first_color(int row) { return kFirstColor + kRowColors * row + 1; }

    explicit ObjPaletteSnes(evermore::span<const std::uint8_t> rom) : rom_(rom) {}

    // Palette ptr (Bank $90) in OBJ-Zeile row (0 bis 7); forced_blank: $0106 Bit 7 beim Aufruf.
    void load(int row, std::uint16_t ptr, bool forced_blank);
    // Andere Farben derselben Warteschlange (Farbblenden, Paletten aus anderem Spielzustand), ab Farbe first (128 bis
    // 255), in der Reihenfolge des Spiels.
    void queue(int first, evermore::span<const std::uint16_t> colors);
    void nmi();

    // Kartenlader in der Zwangsaustastung: $90CBCD füllt CGRAM 16-255 mit 0, danach lädt $90D043 (aus $90908D) je
    // Palettenfamilie der Karte 16 Farben ab Farbe 16 per DMA ($8085FA) aus dem Palettenpuffer. Ab der achten Familie
    // reicht das in die OBJ-Zeilen, im Puffer steht dort noch, was vorher hineingeschrieben wurde. Anzahl der Farben ab
    // 128, die so ins CGRAM kommen (die Figuren laden ihre Paletten erst danach):
    static constexpr std::size_t map_load_colors(std::size_t families) {
        if (families <= kRoomBgFamilies) return 0;
        return std::min<std::size_t>((families - kRoomBgFamilies) * kRowColors, 256 - kFirstColor);
    }
    // buffer: diese Farben aus dem Palettenpuffer ($7E6287 = Farbe 128).
    void map_load(evermore::span<const std::uint16_t> buffer);

    std::array<std::uint16_t, 8> loaded{};   // Zeiger je Zeile, zuletzt geladen
    std::array<std::uint16_t, 128> cgram{};  // CGRAM-Farben 128 bis 255, wie die PPU sie hat

    void write(PpuState& s) const;
    int rom_misses() const { return rom_.misses(); }
    int dropped_uploads() const { return dropped_; }  // Warteschlange voll oder first außerhalb; sollte 0 bleiben

private:
    struct Upload {
        int first;  // CGRAM-Farbe
        std::vector<std::uint16_t> colors;
    };
    SpriteRom rom_;
    std::vector<Upload> queue_;
    int dropped_ = 0;
};

}  // namespace evermore

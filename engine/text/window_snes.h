#pragma once
// SNES-Ausgabe der Textfenster: die Kacheln eines TextWindow im 2bpp-Format des Spiels (Hintergrundkachel, dann
// die Glyphen wie $8CA960 sie in die Bitebenen schreibt), wo sie im VRAM liegen und wie die Tilemap auf sie zeigt
// (Felder $14, $16, $1A, $26, $28 der Fensterstruktur), dazu die Rahmen. Spiellogik braucht das nicht; eine eigene
// Ausgabe ohne SNES-Grenzen zeichnet TextWindow::glyphs direkt.
#include <array>
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "text/window.h"

namespace evermore {

constexpr int kTextMapWord = 0x0800;               // BG-Tilemap der Fenster im VRAM (Wortadresse), Spiegel $7F:C800
constexpr std::uint16_t kBorderTile = 0x0BF0;      // Rahmen: 0BF0 links oben ... 0BF7 rechts unten, Palette 2
constexpr std::uint16_t kBorderSelected = 0xCBF7;  // $8CBA8C: dieselben Kacheln gespiegelt, $CBF7 - Teil

constexpr std::uint16_t kFrameTile = 0x2570;  // Zierrahmen: Zeichen $170-$175, Palette 1, Vorrang

constexpr std::uint16_t kBg3ClosedEntry = 0x03FF;  // Leerkachel ohne Priorität, wie $8CB1AC ein Fenster schließt

// Hintergrundkachel der Fenster ($26, Offset in Bank $C4); 0x1F64 ist das Muster 0 (16 Nullbytes, leer).
constexpr std::uint16_t kWindowPattern0 = 0x1F64;
using WindowPattern = std::array<std::uint8_t, 16>;

// Hintergrundkachel an offset in Bank $C4 (Extraktion, wirft bei zu kurzer ROM).
WindowPattern window_pattern(Bytes rom, std::uint16_t offset = kWindowPattern0);

// Die Kacheln des Fensters wie der WRAM-Puffer des Spiels: 16 * width * height Byte, spaltenweise.
std::vector<std::uint8_t> text_window_tiles(const TextWindow& w, const WindowPattern& pattern);

struct WindowPlacement {
    int map_row = 0;                          // $14 Tilemap-Zeile der linken oberen Kachel
    int map_col = 0;                          // $16 Tilemap-Spalte
    int vram_word = 0;                        // $1A Wortadresse der ersten Kachel
    std::uint16_t attr = 0;                   // $28 zusätzliche Bits der Tilemap-Einträge (Palette, Spiegelung)
    std::uint16_t pattern = kWindowPattern0;  // $26 Hintergrundkachel in Bank $C4
};

// Schreibt die Kacheln des Fensters an vram_word * 2 ins VRAM (64 KiB, Byteadressen).
void text_window_upload(const TextWindow& w, const WindowPattern& pattern, const WindowPlacement& p,
                        evermore::span<std::uint8_t> vram);
// Tilemap-Einträge des Fensters wie $8CB0A0: (vram_word >> 3 | 0x2000 | attr) + Spalte * Höhe + Zeile an
// (map_row + Zeile, map_col + Spalte) der 32x32-Tilemap bei map_word. Fenster und Rahmen laufen wie im Original
// fortlaufend durch die Tilemap: rechts über Spalte 31 hinaus folgt Spalte 0 der nächsten Zeile.
// rows: nur die ersten so vielen Zeilen (Auffahren), 0 alle.
void text_window_tilemap(const TextWindow& w, const WindowPlacement& p, evermore::span<std::uint8_t> vram,
                         int map_word = kTextMapWord, int rows = 0);
// Schließen wie $8CB1AC: das Fenster samt einer Kachel Rand auf die Leerkachel $03FF.
void text_window_close_map(const TextWindow& w, const WindowPlacement& p, evermore::span<std::uint8_t> vram,
                           int map_word = kTextMapWord);
// Rahmen wie $8CBA0E um das Rechteck (col, row, cols, rows), Rahmen eingeschlossen; selected wie $8CBA8C
// (hervorgehoben im Lademenü).
void text_border(evermore::span<std::uint8_t> vram, int col, int row, int cols, int rows, int map_word = kTextMapWord,
                 bool selected = false);
// Rahmen genau um das Fenster (eine Kachel außen herum).
void text_window_border(const TextWindow& w, const WindowPlacement& p, evermore::span<std::uint8_t> vram,
                        int map_word = kTextMapWord);

// Zierrahmen eines Fensters ohne Bit 0 in +$2A ($8CB426, Titelfenster des Ringmenüs), eine Kachel außen herum, mit
// den Zeichen des eingestellten Rahmenstils. Belegt an geraden Breiten (28).
void text_window_frame(const TextWindow& w, const WindowPlacement& p, evermore::span<std::uint8_t> vram,
                       int map_word = kTextMapWord);

}  // namespace evermore

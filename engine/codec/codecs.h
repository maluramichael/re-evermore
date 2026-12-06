#pragma once
// Die drei Kompressionsverfahren der Karten von Secret of Evermore, nach C++ portiert aus
// secret-of-evermore-re (soe/mapbake.py, soe/lz.py; docs/compression.md). Alle gegen Mesen2-Dumps byte-genau
// geprüft (Karte 16: Raster, Stempel, Zeichen). Eingaben sind ROM-Bytes, Ausgaben eigene Daten; Lesen über das
// Ende der ROM hinaus und kaputte Blöcke werfen std::runtime_error mit dem Dateioffset im Text.
#include <cstddef>
#include <cstdint>
#include <vector>

// Bytes (Sicht auf die ROM) liegt in core/bytes.h; über diesen Header bleibt es für alle Nutzer der Codecs sichtbar.
#include "core/bytes.h"

namespace evermore {

// Opcode 3, LZSS ($8C9C5E). src zeigt auf das Opcode-Byte 0x03, danach [size:2] und der Bitstrom.
// 4096-Byte-Ringpuffer, Steuerbit 1 = Literal, 0 = 16-Bit-Token (Position-1 << 4 | Länge-2), Position 0 = Ende.
std::vector<std::uint8_t> lzss_decompress(Bytes rom, std::size_t src);

// Opcode 7, 2D-Wortcodec des Kartenrasters ($8C9EFA). src zeigt auf das Opcode-Byte 0x07. Liefert w*h
// Stempel-IDs (Byte-Offsets im WRAM-Fenster ab $7F0000: base + 8 * index, base = w * h * 2). fc4 ist der
// Startwert des Zählers für neue Stempel ($0FC4): die Zahl der Grasquellen aus Abschnitt 4 des Raums, sonst 0
// (r-bin markov.ts; ohne ihn laufen die Karten mit Gras auseinander, z. B. 24 und 56).
std::vector<std::uint16_t> grid_decompress(Bytes rom, std::size_t src, int width, int height, unsigned fc4 = 0);

// 16-Modus-Kachelcodec der Kartengrafik: ein 16x16-Block mit 128 Byte (vier 4bpp-Kacheln TL, TR, BL, BR).
std::vector<std::uint8_t> tile_decompress(Bytes rom, std::size_t src);

}  // namespace evermore

// Extraktion der Daten des Flugs (scene/flight.h): was $80BE30 lädt und was die Schleife an Tabellen liest.
#include <algorithm>
#include <stdexcept>
#include <string>

#include "codec/codecs.h"
#include "core/format.h"
#include "scene/flight.h"

namespace evermore {
namespace {

constexpr std::uint32_t kSineTable = 0x8088A3, kZoomTable = 0x80F7C4, kDivisorTable = 0x80F904;
constexpr std::uint32_t kRadarSprites = 0x80E1D4;
// Drei Blöcke hintereinander, je Wort Länge und Daten ($80C0D0): Zeichen (LZSS), Palette (roh), Karte (LZSS).
constexpr std::uint32_t kMapBlocks = 0xC637DA;
constexpr std::size_t kMapBytes = 0x4000, kPaletteBytes = 0x200;
constexpr std::uint8_t kCodecRaw = 0, kRawHeader = 3;  // Codec 0: Kennung, Wort Länge, Daten

struct Copy {
    std::uint32_t source;
    std::size_t bytes;
};
constexpr Copy kGroundChars{0xC60000, 0x2000}, kObjChars6000{0xC5228E, 0x200}, kObjChars6800{0xC66BBB, 0x800},
    kObjChars6C00{0xC66FBB, 0x800};

// Farben über der Grundpalette: erster Index, Quelle, Anzahl ($80BE30, $80BF40: OBJ-Paletten $90:BB90 und $90:BBB0,
// Farben 1 bis 15 ab dem zweiten Wort).
struct Colors {
    std::size_t first;
    std::uint32_t source;
    std::size_t count;
};
constexpr std::array<Colors, 4> kColorLoads = {{
    {0x10, 0xC5248E, 16},
    {0xB0, 0xC5224E, 32},
    {0x81, 0x90BB92, 15},
    {0x91, 0x90BBB2, 15},
}};

std::vector<std::uint8_t> copy_rom(Bytes rom, const Copy& c) {
    const std::size_t at = hirom_to_file(c.source);
    require_bytes(rom, at, c.bytes);
    return {rom.begin() + static_cast<std::ptrdiff_t>(at), rom.begin() + static_cast<std::ptrdiff_t>(at + c.bytes)};
}

// Fehler mit der SNES-Adresse des Blocks, at ist der Platz in der Datei.
std::runtime_error bad_block(const char* what, std::size_t at) {
    return std::runtime_error(evermore::format("Flug: {} bei ${:06X}", what, at | 0xC00000));
}

std::vector<std::uint8_t> unpack_block(Bytes rom, std::size_t at, const char* what) {
    std::vector<std::uint8_t> block = lzss_decompress(rom, at);
    if (block.size() != kMapBytes) throw bad_block(what, at);
    return block;
}

void read_map(Bytes rom, FlightData& d) {
    std::size_t at = hirom_to_file(kMapBlocks);
    const std::size_t chars = at + 2;
    at = chars + read_u16(rom, at);
    const std::size_t palette = at + 2;
    at = palette + read_u16(rom, at);
    d.tiles = unpack_block(rom, chars, "Zeichen mit falscher Länge");
    d.tilemap = unpack_block(rom, at + 2, "Karte mit falscher Länge");
    if (read_u8(rom, palette) != kCodecRaw || read_u16(rom, palette + 1) != kPaletteBytes)
        throw bad_block("Palette in unbekannter Form", palette);
    for (std::size_t i = 0; i < d.colors.size(); ++i) d.colors[i] = read_u16(rom, palette + kRawHeader + 2 * i);
}

}  // namespace

FlightData read_flight_data(Bytes rom) {
    FlightData d;
    for (std::size_t i = 0; i < d.sine.size(); ++i)
        d.sine[i] = static_cast<std::int16_t>(read_u16(rom, hirom_to_file(kSineTable) + 2 * i));
    for (std::size_t i = 0; i < d.zoom.size(); ++i) d.zoom[i] = read_u16(rom, hirom_to_file(kZoomTable) + 2 * i);
    for (std::size_t i = 0; i < d.divisor.size(); ++i) d.divisor[i] = read_u8(rom, hirom_to_file(kDivisorTable) + i);
    for (std::size_t i = 0; i < d.radar.size(); ++i) d.radar[i] = read_u8(rom, hirom_to_file(kRadarSprites) + i);
    read_map(rom, d);
    for (const Colors& c : kColorLoads)
        for (std::size_t i = 0; i < c.count; ++i)
            d.colors[c.first + i] = read_u16(rom, hirom_to_file(c.source) + 2 * i);
    d.ground_chars = copy_rom(rom, kGroundChars);
    d.obj_chars_6000 = copy_rom(rom, kObjChars6000);
    d.obj_chars_6800 = copy_rom(rom, kObjChars6800);
    d.obj_chars_6c00 = copy_rom(rom, kObjChars6C00);
    return d;
}

}  // namespace evermore

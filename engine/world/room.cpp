#include "world/room.h"

#include <cstdio>
#include <stdexcept>
#include <string>

namespace evermore {
namespace {

// Fehlertext mit Raum und Dateioffset, z. B. "room 16: unknown block type 5 at offset 0x21A3C0".
std::runtime_error room_error(int room, const std::string& what, std::size_t offset) {
    char text[48];
    std::snprintf(text, sizeof(text), " at offset 0x%06zX", offset);
    return std::runtime_error("room " + std::to_string(room) + ": " + what + text);
}

// Dateioffset der Grafik id (Tabelle $EF0000, 3 Byte je Eintrag als Langzeiger).
std::size_t tile_source(Bytes rom, int room, unsigned id) {
    const std::size_t entry = kTilePointerTable + 3u * id;
    if (id >= static_cast<unsigned>(kTileCount))
        throw room_error(room, "graphic id " + std::to_string(id) + " out of range", entry);
    return hirom_to_file(read_u24(rom, entry));
}

// [len:2][sub:1][size:2] Daten, sub 0 = roh, 3 = LZSS. p rückt hinter den Block.
std::vector<std::uint8_t> block(Bytes rom, int room, std::size_t& p) {
    const unsigned len = read_u16(rom, p), sub = read_u8(rom, p + 2), size = read_u16(rom, p + 3);
    std::vector<std::uint8_t> out;
    if (sub == 0x03) {
        out = lzss_decompress(rom, p + 2);
    } else if (sub == 0x00) {
        for (unsigned i = 0; i < size; ++i) out.push_back(read_u8(rom, p + 5 + i));
    } else {
        throw room_error(room, "unknown block type " + std::to_string(sub), p);
    }
    out.resize(size);
    p += 2 + len;
    return out;
}

// Abschnitt 3 ($909125, $90A5D5): Objekt = [max] und max Schritte zu 5 Byte (Verzögerung, Spalte, Zeile, Form als
// Versatz ab area); Form = [w][h], dann je 8 Zellen ein Maskenbyte (LSB zuerst), je gesetztem Bit ein XOR-Wort.
std::vector<RoomObject> read_objects(Bytes rom, std::size_t table, std::size_t area) {
    std::vector<RoomObject> objects(read_u8(rom, table));
    for (std::size_t k = 0; k < objects.size(); ++k) {
        const std::size_t obj = area + read_u16(rom, table + 1 + 2 * k);
        const unsigned steps = read_u8(rom, obj);
        for (unsigned s = 0; s < steps; ++s) {
            const std::size_t rec = obj + 1 + 5 * s;
            ObjectStep st;
            st.delay = read_u8(rom, rec);
            st.col = static_cast<int>(read_u8(rom, rec + 1));
            st.row = static_cast<int>(read_u8(rom, rec + 2));
            std::size_t q = area + read_u16(rom, rec + 3);
            st.width = static_cast<int>(read_u8(rom, q));
            st.height = static_cast<int>(read_u8(rom, q + 1));
            q += 2;
            unsigned mask = 0;
            for (int i = 0; i < st.width * st.height; ++i) {
                if (i % 8 == 0) mask = read_u8(rom, q++);
                if (mask >> (i % 8) & 1) {
                    st.cells.push_back({i % st.width, i / st.width, read_u16(rom, q)});
                    q += 2;
                }
            }
            objects[k].steps.push_back(std::move(st));
        }
    }
    return objects;
}

// Palettenfamilien und Farbzyklen hinter dem Kopf und den Auslösern; p rückt hinter beide Listen.
void read_families_and_cycles(Bytes rom, std::size_t& p, Room& r) {
    const unsigned nfam = read_u8(rom, p);
    for (unsigned k = 0; k < nfam; ++k) r.families.push_back(read_u16(rom, p + 1 + 2 * k));
    p += 1 + 2 * nfam;
    const unsigned ncyc = read_u8(rom, p);
    for (unsigned k = 0; k < ncyc; ++k)
        r.cycles.push_back({read_u8(rom, p + 1 + 3 * k), read_u8(rom, p + 2 + 3 * k),
                            static_cast<std::int8_t>(read_u8(rom, p + 3 + 3 * k))});
    p += 1 + 3 * ncyc;
}

// Block 1: die Grafikliste als 16-Bit-Differenzen.
void read_graphics(Bytes rom, std::size_t& p, Room& r) {
    const std::vector<std::uint8_t> deltas = block(rom, r.index, p);
    unsigned acc = 0;
    for (std::size_t k = 0; k + 1 < deltas.size(); k += 2) {
        acc = (acc + read_u16(deltas, k)) & 0xFFFF;
        r.graphics.push_back(static_cast<std::uint16_t>(acc));
    }
}

// Abschnitt 2, animierte Kacheln: Bild 0 jedes Kanals kommt als weiterer Slot hinzu. p rückt hinter den Abschnitt.
void read_animations(Bytes rom, std::size_t& p, Room& r) {
    const unsigned channels = read_u8(rom, p), anim_len = read_u16(rom, p + 1);
    const std::size_t table = p + 3;
    r.anim_first_slot = static_cast<int>(r.graphics.size());
    for (unsigned c = 0; c < channels; ++c) {
        const unsigned frames = read_u16(rom, table + 4 * c + 2);
        r.graphics.push_back(read_u16(rom, table + frames + 1));
        AnimChannel ch;
        ch.group = read_u8(rom, table + 4 * c);
        const unsigned count = read_u8(rom, table + 4 * c + 1);
        for (unsigned f = 0; f < count; ++f) {
            AnimFrame fr;
            fr.ticks = read_u8(rom, table + frames + 3 * f);
            fr.graphic = read_u16(rom, table + frames + 3 * f + 1);
            const std::size_t src = tile_source(rom, r.index, fr.graphic);
            for (std::size_t i = 0; i < fr.chars.size(); ++i) fr.chars[i] = read_u8(rom, src + 1 + i);
            ch.frames.push_back(fr);
        }
        r.anims.push_back(std::move(ch));
    }
    p = table + anim_len;
}

// Block 2 (Raster) und Abschnitt 4 (Gras): das erste Byte von Abschnitt 4 (Zahl der Grasquellen) startet den
// Stempelzähler des Rastercodecs. p rückt hinter Abschnitt 4.
void read_grid(Bytes rom, std::size_t& p, Room& r) {
    const unsigned grid_len = read_u16(rom, p);
    const std::size_t grass = p + 2 + grid_len;
    const unsigned fc4 = read_u16(rom, grass) ? read_u8(rom, grass + 2) : 0;
    r.grid = grid_decompress(rom, p + 2, r.width, r.height, fc4);
    p = grass;
    p += 2 + read_u16(rom, p);
}

// Block 3: drei Scheiben gleicher Länge (BG1, BG2, Kollision), je ein Wort pro Stempel.
void read_stamps(Bytes rom, std::size_t& p, Room& r) {
    const std::vector<std::uint8_t> planar = block(rom, r.index, p);
    const std::size_t n = planar.size() / 6;
    for (std::size_t k = 0; k < n; ++k)
        r.stamps.push_back({read_u16(planar, 2 * k), read_u16(planar, 2 * (n + k)), read_u16(planar, 2 * (2 * n + k))});
}

// Zeichen wie der Lader sie ins VRAM legt: je Slot vier 8x8-Zeichen in Quadrantenfolge.
void load_chars(Bytes rom, Room& r) {
    r.chars.assign(0x8000, 0);
    for (std::size_t slot = 0; slot < r.graphics.size() && slot < 256; ++slot) {
        const std::vector<std::uint8_t> tile = tile_decompress(rom, tile_source(rom, r.index, r.graphics[slot]));
        const int c = slot_chr(static_cast<int>(slot));
        const int quad[4] = {0, 1, 16, 17};
        for (int q = 0; q < 4; ++q) {
            const std::size_t dst = static_cast<std::size_t>(c + quad[q]) * 32;
            if (dst + 32 <= r.chars.size())
                for (int i = 0; i < 32; ++i) r.chars[dst + i] = tile[static_cast<std::size_t>(32 * q + i)];
        }
    }
}

// BG-Paletten 1 bis 7 aus den ersten sieben Familien.
void load_palettes(Bytes rom, Room& r) {
    for (std::size_t f = 0; f < r.families.size() && f < 7; ++f)
        for (std::size_t k = 0; k < 16; ++k)
            r.cgram[f + 1][k] = read_u16(rom, kPaletteBase + 32u * r.families[f] + 2 * k);
}

}  // namespace

const Stamp& Room::stamp_at(int cell) const {
    const int id = grid.at(static_cast<std::size_t>(cell));
    const int k = (id - width * height * 2) / 8;
    return stamps.at(static_cast<std::size_t>(k));
}

std::size_t room_offset(Bytes rom, int index) {
    if (index < 0 || index >= kRoomCount)
        throw std::runtime_error("room index " + std::to_string(index) + " out of range (0 to " +
                                 std::to_string(kRoomCount - 1) + ")");
    const std::size_t rec = kRoomPointerTable + 4u * static_cast<std::size_t>(index);
    return hirom_to_file(read_u24(rom, rec + 1));
}

int slot_chr(int slot) {
    return (slot / 8) * 0x20 + (slot % 8) * 2;
}

Room read_room(Bytes rom, int index) {
    Room r;
    r.index = index;
    std::size_t p = room_offset(rom, index);
    r.width = read_u8(rom, p + 2);
    r.height = read_u8(rom, p + 3);
    for (std::size_t i = 0; i < r.header.size(); ++i) r.header[i] = read_u8(rom, p + i);
    p += 13;                    // Kopf
    p += 2 + read_u16(rom, p);  // Trittauslöser
    p += 2 + read_u16(rom, p);  // B-Auslöser
    read_families_and_cycles(rom, p, r);
    read_graphics(rom, p, r);
    read_animations(rom, p, r);
    const std::size_t objects_at = p;  // Abschnitt 3, Objekte: n, dann n Versätze ab dem Ende von Block 3
    p += 1 + 2 * u8(rom, p);
    const unsigned grid_len = u16(rom, p);
    // Abschnitt 4 (Gras) folgt auf Block 2; sein erstes Byte (Zahl der Grasquellen) startet den Stempelzähler.
    const std::size_t cut = p + 2 + grid_len;
    const unsigned fc4 = u16(rom, cut) ? u8(rom, cut + 2) : 0;
    r.grid = grid_decompress(rom, p + 2, r.width, r.height, fc4);  // Block 2
    p = cut;
    p += 2 + u16(rom, p);      // Abschnitt 4, Gras
    r.planar = block(rom, p);  // Block 3: drei Scheiben BG1, BG2, Kollision
    const std::vector<std::uint8_t>& planar = r.planar;
    const std::size_t n = planar.size() / 6;
    auto word = [&](std::size_t i) { return static_cast<std::uint16_t>(planar[2 * i] | planar[2 * i + 1] << 8); };
    for (std::size_t k = 0; k < n; ++k) r.stamps.push_back({word(k), word(n + k), word(2 * n + k)});
    r.objects = read_objects(rom, objects_at, p);
    load_chars(rom, r);
    load_palettes(rom, r);
    return r;
}

}  // namespace evermore

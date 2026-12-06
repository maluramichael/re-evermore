#include "world/room.h"

#include <stdexcept>

namespace evermore {
namespace {

unsigned u8(Bytes rom, std::size_t o) {
    if (o >= rom.size()) throw std::out_of_range("room data past the end of the ROM");
    return rom[o];
}
unsigned u16(Bytes rom, std::size_t o) {
    return u8(rom, o) | u8(rom, o + 1) << 8;
}

// [len:2][sub:1][size:2] Daten, sub 0 = roh, 3 = LZSS. p rückt hinter den Block.
std::vector<std::uint8_t> block(Bytes rom, std::size_t& p) {
    const unsigned len = u16(rom, p), sub = u8(rom, p + 2), size = u16(rom, p + 3);
    std::vector<std::uint8_t> out;
    if (sub == 0x03) {
        out = lzss_decompress(rom, p + 2);
    } else if (sub == 0x00) {
        for (unsigned i = 0; i < size; ++i) out.push_back(static_cast<std::uint8_t>(u8(rom, p + 5 + i)));
    } else {
        throw std::runtime_error("unknown block type in room data");
    }
    out.resize(size);
    p += 2 + len;
    return out;
}

// Abschnitt 3 ($909125, $90A5D5): Objekt = [max] und max Schritte zu 5 Byte (Verzögerung, Spalte, Zeile, Form als
// Versatz ab area); Form = [w][h], dann je 8 Zellen ein Maskenbyte (LSB zuerst), je gesetztem Bit ein XOR-Wort.
std::vector<RoomObject> read_objects(Bytes rom, std::size_t table, std::size_t area) {
    std::vector<RoomObject> objects(u8(rom, table));
    for (std::size_t k = 0; k < objects.size(); ++k) {
        const std::size_t obj = area + u16(rom, table + 1 + 2 * k);
        const unsigned steps = u8(rom, obj);
        for (unsigned s = 0; s < steps; ++s) {
            const std::size_t rec = obj + 1 + 5 * s;
            ObjectStep st;
            st.delay = static_cast<std::uint8_t>(u8(rom, rec));
            st.col = static_cast<int>(u8(rom, rec + 1));
            st.row = static_cast<int>(u8(rom, rec + 2));
            std::size_t q = area + u16(rom, rec + 3);
            st.width = static_cast<int>(u8(rom, q));
            st.height = static_cast<int>(u8(rom, q + 1));
            q += 2;
            unsigned mask = 0;
            for (int i = 0; i < st.width * st.height; ++i) {
                if (i % 8 == 0) mask = u8(rom, q++);
                if (mask >> (i % 8) & 1) {
                    st.cells.push_back({i % st.width, i / st.width, static_cast<std::uint16_t>(u16(rom, q))});
                    q += 2;
                }
            }
            objects[k].steps.push_back(std::move(st));
        }
    }
    return objects;
}

}  // namespace

const Stamp& Room::stamp_at(int cell) const {
    const int id = grid.at(static_cast<std::size_t>(cell));
    const int k = (id - width * height * 2) / 8;
    return stamps.at(static_cast<std::size_t>(k));
}

std::size_t room_offset(Bytes rom, int index) {
    if (index < 0 || index >= kRoomCount) throw std::out_of_range("room index out of range");
    const std::size_t rec = kRoomPointerTable + 4u * static_cast<std::size_t>(index);
    const unsigned snes = u8(rom, rec + 1) | u8(rom, rec + 2) << 8 | u8(rom, rec + 3) << 16;
    return snes & 0x3FFFFF;
}

int slot_chr(int slot) {
    return (slot / 8) * 0x20 + (slot % 8) * 2;
}

Room read_room(Bytes rom, int index) {
    Room r;
    r.index = index;
    std::size_t p = room_offset(rom, index);
    r.width = static_cast<int>(u8(rom, p + 2));
    r.height = static_cast<int>(u8(rom, p + 3));
    for (std::size_t i = 0; i < r.header.size(); ++i) r.header[i] = static_cast<std::uint8_t>(u8(rom, p + i));
    p += 13;               // Kopf
    p += 2 + u16(rom, p);  // Trittauslöser
    p += 2 + u16(rom, p);  // B-Auslöser
    const unsigned nfam = u8(rom, p);
    for (unsigned k = 0; k < nfam; ++k) r.families.push_back(static_cast<std::uint16_t>(u16(rom, p + 1 + 2 * k)));
    p += 1 + 2 * nfam;
    const unsigned ncyc = u8(rom, p);  // Palettenzyklen
    for (unsigned k = 0; k < ncyc; ++k)
        r.cycles.push_back({static_cast<std::uint8_t>(u8(rom, p + 1 + 3 * k)),
                            static_cast<std::uint8_t>(u8(rom, p + 2 + 3 * k)),
                            static_cast<std::int8_t>(u8(rom, p + 3 + 3 * k))});
    p += 1 + 3 * ncyc;
    const std::vector<std::uint8_t> deltas = block(rom, p);  // Block 1: Grafikliste als 16-Bit-Differenzen
    unsigned acc = 0;
    for (std::size_t k = 0; k + 1 < deltas.size(); k += 2) {
        acc = (acc + (deltas[k] | deltas[k + 1] << 8)) & 0xFFFF;
        r.graphics.push_back(static_cast<std::uint16_t>(acc));
    }
    // Abschnitt 2, animierte Kacheln: Bild 0 jedes Kanals kommt als weiterer Slot hinzu.
    const unsigned channels = u8(rom, p), anim_len = u16(rom, p + 1);
    const std::size_t table = p + 3;
    r.anim_first_slot = static_cast<int>(r.graphics.size());
    for (unsigned c = 0; c < channels; ++c) {
        const unsigned frames = u16(rom, table + 4 * c + 2);
        r.graphics.push_back(static_cast<std::uint16_t>(u16(rom, table + frames + 1)));
        AnimChannel ch;
        ch.group = static_cast<std::uint8_t>(u8(rom, table + 4 * c));
        const unsigned count = u8(rom, table + 4 * c + 1);
        for (unsigned f = 0; f < count; ++f) {
            AnimFrame fr;
            fr.ticks = static_cast<std::uint8_t>(u8(rom, table + frames + 3 * f));
            fr.graphic = static_cast<std::uint16_t>(u16(rom, table + frames + 3 * f + 1));
            if (fr.graphic >= kTileCount) throw std::runtime_error("animation graphic out of range");
            const std::size_t o = kTilePointerTable + 3u * fr.graphic;
            const std::size_t src = (u8(rom, o) | u8(rom, o + 1) << 8 | u8(rom, o + 2) << 16) & 0x3FFFFF;
            for (std::size_t i = 0; i < fr.chars.size(); ++i)
                fr.chars[i] = static_cast<std::uint8_t>(u8(rom, src + 1 + i));
            ch.frames.push_back(fr);
        }
        r.anims.push_back(std::move(ch));
    }
    p = table + anim_len;
    const std::size_t objects_at = p;  // Abschnitt 3, Objekte: n, dann n Versätze ab dem Ende von Block 3
    p += 1 + 2 * u8(rom, p);
    const unsigned grid_len = u16(rom, p);
    // Abschnitt 4 (Gras) folgt auf Block 2; sein erstes Byte (Zahl der Grasquellen) startet den Stempelzähler.
    const std::size_t cut = p + 2 + grid_len;
    const unsigned fc4 = u16(rom, cut) ? u8(rom, cut + 2) : 0;
    r.grid = grid_decompress(rom, p + 2, r.width, r.height, fc4);  // Block 2
    p = cut;
    p += 2 + u16(rom, p);                                    // Abschnitt 4, Gras
    const std::vector<std::uint8_t> planar = block(rom, p);  // Block 3: drei Scheiben BG1, BG2, Kollision
    const std::size_t n = planar.size() / 6;
    auto word = [&](std::size_t i) { return static_cast<std::uint16_t>(planar[2 * i] | planar[2 * i + 1] << 8); };
    for (std::size_t k = 0; k < n; ++k) r.stamps.push_back({word(k), word(n + k), word(2 * n + k)});
    r.objects = read_objects(rom, objects_at, p);

    // Zeichen wie der Lader sie ins VRAM legt.
    r.chars.assign(0x8000, 0);
    for (std::size_t slot = 0; slot < r.graphics.size() && slot < 256; ++slot) {
        const unsigned g = r.graphics[slot];
        if (g >= static_cast<unsigned>(kTileCount)) throw std::runtime_error("graphic id out of range");
        const std::size_t o = kTilePointerTable + 3u * g;
        const std::size_t src = (u8(rom, o) | u8(rom, o + 1) << 8 | u8(rom, o + 2) << 16) & 0x3FFFFF;
        const std::vector<std::uint8_t> tile = tile_decompress(rom, src);
        const int c = slot_chr(static_cast<int>(slot));
        const int quad[4] = {0, 1, 16, 17};
        for (int q = 0; q < 4; ++q) {
            const std::size_t dst = static_cast<std::size_t>(c + quad[q]) * 32;
            if (dst + 32 <= r.chars.size())
                for (int i = 0; i < 32; ++i) r.chars[dst + i] = tile[static_cast<std::size_t>(32 * q + i)];
        }
    }
    for (std::size_t f = 0; f < r.families.size() && f < 7; ++f)
        for (std::size_t k = 0; k < 16; ++k)
            r.cgram[f + 1][k] = static_cast<std::uint16_t>(u16(rom, kPaletteBase + 32u * r.families[f] + 2 * k));
    return r;
}

}  // namespace evermore

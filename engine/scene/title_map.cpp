#include "scene/title_map.h"

#include <stdexcept>

namespace evermore {
namespace {

unsigned rd8(Bytes rom, std::size_t o) {
    if (o >= rom.size()) throw std::out_of_range("room data past the end of the ROM");
    return rom[o];
}
unsigned rd16(Bytes rom, std::size_t o) { return rd8(rom, o) | rd8(rom, o + 1) << 8; }

void put_word(std::vector<std::uint8_t>& mem, std::uint32_t byte_addr, std::uint16_t v) {
    mem[byte_addr & 0xFFFF] = static_cast<std::uint8_t>(v);
    mem[(byte_addr + 1) & 0xFFFF] = static_cast<std::uint8_t>(v >> 8);
}

// VRAM-DMA wie der NMI sie ausführt: Wortadresse, Schrittweite 1 (VMAIN $80) oder 32 (VMAIN $81).
void vram_dma(PpuState& ppu, unsigned word, const std::uint8_t* src, std::size_t bytes, unsigned step = 1) {
    for (std::size_t i = 0; i < bytes; i += 2) {
        const unsigned a = (word * 2) & 0xFFFF;
        ppu.vram[a] = src[i];
        ppu.vram[a + 1] = src[i + 1];
        word += step;
    }
}

// Sprungweite einer Ebene: Tilemap-Wortadresse, Wort im Datensatz, Puffer im WRAM.
constexpr unsigned kTilemap[2] = {0x0000, 0x0400};
constexpr unsigned kWindowColumns = 17;  // $0FAE beim Titel
constexpr unsigned kWindowRows = 15;

}  // namespace

MapScreenData extract_map_screen(Bytes rom, int room_index) {
    MapScreenData d;
    d.room = read_room(rom, room_index);
    // Stempeldaten wie entpackt: drei Scheiben zu n Wörtern.
    const std::size_t n = d.room.stamps.size();
    d.planar.resize(6 * n);
    for (std::size_t k = 0; k < n; ++k) {
        const std::uint16_t w[3] = {d.room.stamps[k].bg1, d.room.stamps[k].bg2, d.room.stamps[k].collision};
        for (int s = 0; s < 3; ++s) {
            d.planar[2 * (s * n + k)] = static_cast<std::uint8_t>(w[s]);
            d.planar[2 * (s * n + k) + 1] = static_cast<std::uint8_t>(w[s] >> 8);
        }
    }
    // Bis Abschnitt 2 laufen (Aufbau wie world/room.cpp, secret-of-evermore-re docs/maps.md).
    std::size_t p = room_offset(rom, room_index) + 13;
    p += 2 + rd16(rom, p);
    p += 2 + rd16(rom, p);
    p += 1 + 2 * rd8(rom, p);
    p += 1 + 3 * rd8(rom, p);
    p += 2 + rd16(rom, p);
    // Abschnitt 2: [Kanäle:1][Länge:2], je Kanal [Startzähler:1][Bilder:1][Versatz:2], Bild = [Ticks:1][Grafik:2].
    const unsigned channels = rd8(rom, p);
    const std::size_t table = p + 3;
    for (unsigned c = 0; c < channels; ++c) {
        const unsigned frames = rd8(rom, table + 4 * c + 1), off = rd16(rom, table + 4 * c + 2);
        std::vector<MapAnimFrame> list;
        std::vector<int> idx;
        for (unsigned f = 0; f < frames; ++f) {
            const MapAnimFrame fr{static_cast<std::uint8_t>(rd8(rom, table + off + 3 * f)),
                                  static_cast<std::uint16_t>(rd16(rom, table + off + 3 * f + 1))};
            list.push_back(fr);
            // $90A235: Zeiger aus $EF0000, +1 überspringt das Infobyte, 128 Byte roh (zwei DMAs zu 64 Byte).
            const std::size_t t = kTilePointerTable + 3u * fr.graphic;
            const std::size_t src = (rd8(rom, t) | rd8(rom, t + 1) << 8 | rd8(rom, t + 2) << 16) & 0x3FFFFF;
            std::array<std::uint8_t, 128> block{};
            for (std::size_t i = 0; i < block.size(); ++i) block[i] = static_cast<std::uint8_t>(rd8(rom, src + 1 + i));
            idx.push_back(static_cast<int>(d.anim_blocks.size()));
            d.anim_blocks.push_back(block);
        }
        d.channels.push_back(list);
        d.anim_block_index.push_back(idx);
    }
    return d;
}

MapScreen::MapScreen(const MapScreenData& data) : d_(data) {
    const Room& r = d_.room;
    const std::uint32_t base = static_cast<std::uint32_t>(r.width * r.height * 2);
    for (std::size_t i = 0; i < r.grid.size(); ++i) put_word(bank7f_, static_cast<std::uint32_t>(2 * i), r.grid[i]);
    const std::size_t n = r.stamps.size();
    for (std::size_t k = 0; k < n; ++k) {
        const std::uint32_t a = base + static_cast<std::uint32_t>(8 * k);
        put_word(bank7f_, a, r.stamps[k].bg1);
        put_word(bank7f_, a + 2, r.stamps[k].bg2);
        put_word(bank7f_, a + 4, r.stamps[k].collision);
    }
    // Opcode 7 belegt Datensatzplätze mit ihrer eigenen Adresse vor; hinter dem letzten Datensatz bleibt einer stehen
    // (Karte 97, gemessen im WRAM-Abzug).
    const std::uint32_t spare = base + static_cast<std::uint32_t>(8 * n);
    for (int i = 0; i < 4; ++i) put_word(bank7f_, spare + 2 * i, static_cast<std::uint16_t>(spare));
    // Ringpuffer $7FA000 des LZSS-Entpackers: Grafikliste (Block 1, Differenzen), dann Block 3.
    const std::size_t block1 = r.graphics.size() - d_.channels.size();
    std::size_t w = 0;
    std::uint16_t prev = 0;
    for (std::size_t k = 0; k < block1; ++k, w += 2) {
        const auto delta = static_cast<std::uint16_t>(r.graphics[k] - prev);
        prev = r.graphics[k];
        bank7f_[0xA000 + (w & 0xFFF)] = static_cast<std::uint8_t>(delta);
        bank7f_[0xA000 + ((w + 1) & 0xFFF)] = static_cast<std::uint8_t>(delta >> 8);
    }
    for (std::size_t i = 0; i < d_.planar.size(); ++i) bank7f_[0xA000 + (i & 0xFFF)] = d_.planar[i];
    // $90A0E5 legt die Grafik-IDs von Bild 0 der Kanäle an den Anfang desselben Puffers.
    for (std::size_t c = 0; c < d_.channels.size(); ++c)
        put_word(bank7f_, static_cast<std::uint32_t>(0xA000 + 2 * c), d_.channels[c].empty() ? 0 : d_.channels[c][0].graphic);
    // $7FC300: Grafikliste als Summen.
    for (std::size_t k = 0; k < block1; ++k) put_word(bank7f_, static_cast<std::uint32_t>(0xC300 + 2 * k), r.graphics[k]);
    // $7FC800: Puffer der BG3-Tilemap ($8CB3C5), $0FFF, HUD-Rechteck ($8F87D4: x 3, y 24, 28 x 4) $23FF.
    for (std::uint32_t i = 0; i < 0x400; ++i) {
        const unsigned row = i / 32, col = i % 32;
        put_word(bank7f_, 0xC800 + 2 * i, (row >= 24 && row < 28 && col >= 3 && col < 31) ? 0x23FF : 0x0FFF);
    }
    timer_.assign(d_.channels.size(), 0);
    frame_.assign(d_.channels.size(), 0);
    first_anim_slot_ = static_cast<int>(block1) + 128;  // $1070: Slot 128 liegt am Zeichenanfang VRAM $4000
}

std::uint16_t MapScreen::bank_word(std::uint32_t addr) const {
    return static_cast<std::uint16_t>(bank7f_[addr & 0xFFFF] | bank7f_[(addr + 1) & 0xFFFF] << 8);
}

std::uint16_t MapScreen::cell_word(std::uint32_t x, int bg) const {
    // LDA $7F0000,X (Zeiger der Zelle), dann LDA [$26],Y mit $26 = 0 (BG1) oder 2 (BG2).
    return bank_word(static_cast<std::uint32_t>(bank_word(x) + 2 * bg));
}

void MapScreen::upload_graphics(PpuState& ppu) const {
    std::copy(d_.planar.begin(), d_.planar.end(), ppu.vram.begin() + 0x4000);
    const Room& r = d_.room;
    const int quad[4] = {0, 1, 16, 17};
    for (std::size_t slot = 0; slot < r.graphics.size() && slot < 256; ++slot) {
        const int c = slot_chr(static_cast<int>(slot));
        for (int q : quad) {
            const std::size_t t = static_cast<std::size_t>(c + q) * 32;
            if (t + 32 > r.chars.size()) continue;
            std::copy(r.chars.begin() + static_cast<std::ptrdiff_t>(t), r.chars.begin() + static_cast<std::ptrdiff_t>(t + 32),
                      ppu.vram.begin() + static_cast<std::ptrdiff_t>(0x4000 + t));
        }
    }
}

void MapScreen::fill(PpuState& ppu, int bg, std::uint16_t hofs, std::uint16_t vofs) const {
    const unsigned map = kTilemap[bg];
    std::fill(ppu.vram.begin() + map * 2, ppu.vram.begin() + map * 2 + 0x800, std::uint8_t{0});
    const unsigned c0 = (hofs & 0x0FF0u) >> 4, r0 = ((vofs + 1u) & 0x0FF0u) >> 4;
    const unsigned w = static_cast<unsigned>(d_.room.width);
    for (unsigned rr = 0; rr < kWindowRows; ++rr) {
        const unsigned row = r0 + rr;
        for (unsigned cc = 0; cc < kWindowColumns; ++cc) {
            const unsigned col = c0 + cc;
            const std::uint16_t v = cell_word(((row * w + col) * 2) & 0xFFFF, bg);
            const unsigned a = map + (row & 31) * 32 + (col & 31);
            put_word(ppu.vram, a * 2, v);
        }
    }
}

void MapScreen::start_stream(std::uint16_t hofs, std::uint16_t vofs) {
    for (int bg = 0; bg < 2; ++bg) {
        col_[bg] = hofs >> 4;
        row_[bg] = static_cast<std::uint16_t>(vofs + 1) >> 4;
    }
}

void MapScreen::stream(PpuState& ppu, std::uint16_t hofs, std::uint16_t vofs) {
    const unsigned w = static_cast<unsigned>(d_.room.width);
    for (int bg = 0; bg < 2; ++bg) {
        const int c = hofs >> 4, dx = c - col_[bg];
        col_[bg] = c;
        const int r = static_cast<std::uint16_t>(vofs + 1) >> 4, dy = r - row_[bg];
        row_[bg] = r;
        if (dy != 0) {  // $9099A1
            const unsigned row = static_cast<unsigned>(dy > 0 ? r + 14 : r);
            std::uint32_t x = ((row * w + static_cast<unsigned>(c)) * 2) & 0xFFFF;
            unsigned y = (static_cast<unsigned>(c) & 31) * 2;
            for (unsigned i = 0; i < kWindowColumns; ++i) {
                const std::uint16_t v = cell_word(x, bg);
                rowbuf_[bg][y] = static_cast<std::uint8_t>(v);
                rowbuf_[bg][y + 1] = static_cast<std::uint8_t>(v >> 8);
                x += 2;
                y = (y + 2) & 0x3F;
            }
            vram_dma(ppu, kTilemap[bg] | ((row & 31) * 32), rowbuf_[bg].data(), 0x40, 1);
        }
        if (dx != 0) {  // $909A00
            const unsigned col = static_cast<unsigned>(dx > 0 ? c + static_cast<int>(kWindowColumns) - 1 : c);
            std::uint32_t x = ((static_cast<unsigned>(r) * w + col) * 2) & 0xFFFF;
            unsigned y = (static_cast<unsigned>(r) & 31) * 2;
            for (unsigned i = 0; i < kWindowRows; ++i) {
                const std::uint16_t v = cell_word(x, bg);
                colbuf_[bg][y] = static_cast<std::uint8_t>(v);
                colbuf_[bg][y + 1] = static_cast<std::uint8_t>(v >> 8);
                x = (x + w * 2) & 0xFFFF;
                y = (y + 2) & 0x3F;
            }
            vram_dma(ppu, kTilemap[bg] | (col & 31), colbuf_[bg].data(), 0x40, 32);
        }
    }
}

FieldCarry MapScreen::carry() const {
    FieldCarry c;
    c.bank7f = bank7f_;
    for (std::size_t l = 0; l < 2; ++l)
        for (std::size_t k = 0; k < 32; ++k) {
            c.row_buffer[l][k] = static_cast<std::uint16_t>(rowbuf_[l][2 * k] | rowbuf_[l][2 * k + 1] << 8);
            c.col_buffer[l][k] = static_cast<std::uint16_t>(colbuf_[l][2 * k] | colbuf_[l][2 * k + 1] << 8);
        }
    return c;
}

void MapScreen::tick_animation(PpuState& ppu) {
    int uploads = 10;
    const std::size_t n = d_.channels.size();
    for (std::size_t c = 0; c < n; ++c) {
        timer_[c] = static_cast<std::uint8_t>(timer_[c] - 1);
        if (timer_[c] < 0x80) continue;  // BPL: noch nicht abgelaufen
        const auto& list = d_.channels[c];
        frame_[c] = static_cast<std::uint8_t>((frame_[c] + 1) % list.size());
        timer_[c] = static_cast<std::uint8_t>(timer_[c] + list[frame_[c]].ticks);
        const unsigned s = static_cast<unsigned>(static_cast<int>(c) + first_anim_slot_) * 32;
        const unsigned word = (s & 0xE0) | ((s << 1) & 0xFE00);
        const auto& block = d_.anim_blocks[static_cast<std::size_t>(d_.anim_block_index[c][frame_[c]])];
        vram_dma(ppu, word, block.data(), 0x40);
        vram_dma(ppu, word | 0x100, block.data() + 0x40, 0x40);
        if (--uploads == 0) {  // $90A273: die übrigen Kanäle zählen nur herunter
            for (++c; c < n; ++c) timer_[c] = static_cast<std::uint8_t>(timer_[c] - 1);
            break;
        }
    }
}

}  // namespace evermore

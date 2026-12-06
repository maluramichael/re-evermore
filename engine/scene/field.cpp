#include "scene/field.h"

#include <algorithm>

namespace evermore {
namespace {

constexpr int kChrByte = 0x4000;    // BG-Zeichen im VRAM
constexpr int kMapWord[2] = {0x0000, 0x0400};  // Tilemaps BG1, BG2 (Wortadressen, BGnSC $00 und $04)

// PPU-Multiplikation wie $211B/$211C/$2135: 16 Bit mit Vorzeichen mal 8 Bit mit Vorzeichen, Bits 8 bis 23.
std::uint16_t ppu_mul_high(std::uint16_t a, std::uint8_t b) {
    const std::int32_t p = static_cast<std::int16_t>(a) * static_cast<std::int8_t>(b);
    return static_cast<std::uint16_t>(p >> 8);
}

// Was der Kartenlader in Bank $7F schreibt (siehe FieldCarry).
void load_bank7f(const Room& room, std::vector<std::uint8_t>& bank) {
    bank.resize(0x10000, 0);
    auto put = [&](std::size_t a, std::uint16_t v) {
        bank[a & 0xFFFF] = static_cast<std::uint8_t>(v);
        bank[(a + 1) & 0xFFFF] = static_cast<std::uint8_t>(v >> 8);
    };
    const std::size_t cells = static_cast<std::size_t>(room.width) * static_cast<std::size_t>(room.height);
    for (std::size_t i = 0; i < cells && i < room.grid.size(); ++i) put(2 * i, room.grid[i]);
    const std::size_t base = cells * 2;
    for (std::size_t k = 0; k < room.stamps.size(); ++k) {
        const std::uint16_t w[4] = {room.stamps[k].bg1, room.stamps[k].bg2, room.stamps[k].collision, 0};
        for (std::size_t j = 0; j < 4; ++j) put(base + 8 * k + 2 * j, w[j]);
    }
    // Der Rastercodec belegt den nächsten freien Satz vor: alle vier Wörter zeigen auf ihn selbst (Mesen-Abzüge).
    const std::size_t self = base + 8 * room.stamps.size();
    for (std::size_t j = 0; j < 4; ++j) put(self + 2 * j, static_cast<std::uint16_t>(self));
}

}  // namespace

FieldScene::FieldScene(const Room& room, FieldCarry carry)
    : row_buffer(carry.row_buffer), col_buffer(carry.col_buffer), room_(room), grid_(std::move(carry.bank7f)) {
    load_bank7f(room, grid_);
    std::copy(room.chars.begin(), room.chars.begin() + static_cast<std::ptrdiff_t>(std::min<std::size_t>(room.chars.size(), 0x8000)),
              vram.begin() + kChrByte);
    for (std::size_t r = 1; r < 8; ++r)
        for (std::size_t c = 0; c < 16; ++c) palette[r * 16 + c] = room.cgram[r][c];
    cgram = palette;
    anim.assign(room.anims.size(), AnimState{});

    // Farbzyklen registrieren wie $90D532: Platz 2*Zeile, bei Belegung der Nachbar darüber oder darunter.
    for (const PaletteCycle& pc : room.cycles) {
        int x = ((pc.b0 & 0x70) >> 4) * 2;
        const std::uint8_t first = static_cast<std::uint8_t>(x * 8 + (pc.b0 & 0x0F));
        if (cycles[static_cast<std::size_t>(x)].speed != 0 && cycles[static_cast<std::size_t>(x)].first != first) {
            ++x;
            if (cycles[static_cast<std::size_t>(x)].first != first && cycles[static_cast<std::size_t>(x)].speed != 0) x -= 2;
        }
        CycleSlot& s = cycles[static_cast<std::size_t>(x & 31)];
        s.first = first;
        s.speed = pc.speed;
        if (pc.speed >= 0) {
            s.counter = static_cast<std::uint8_t>(pc.speed);
            s.b = pc.length;
            s.a = 0;
        } else {
            s.counter = static_cast<std::uint8_t>(-pc.speed);
            s.a = pc.length;
            s.b = 0;
        }
    }
}

std::uint16_t FieldScene::grid_word(std::uint32_t byte) const {
    return static_cast<std::uint16_t>(grid_[byte & 0xFFFF] | grid_[(byte + 1) & 0xFFFF] << 8);
}

std::uint16_t FieldScene::cell_word(int layer, std::uint32_t cell_byte) const {
    return grid_word(static_cast<std::uint32_t>(grid_word(cell_byte)) + static_cast<std::uint32_t>(2 * layer));
}

void FieldScene::put_tilemap(int layer, int index, std::uint16_t v, bool queued) {
    const int o = (kMapWord[layer] + (index & 0x3FF)) * 2;
    if (queued) {
        vram_queue_.emplace_back(o, static_cast<std::uint8_t>(v));
        vram_queue_.emplace_back(o + 1, static_cast<std::uint8_t>(v >> 8));
        return;
    }
    vram[static_cast<std::size_t>(o)] = static_cast<std::uint8_t>(v);
    vram[static_cast<std::size_t>(o) + 1] = static_cast<std::uint8_t>(v >> 8);
}

void FieldScene::nmi() {
    for (const auto& [o, v] : vram_queue_) vram[static_cast<std::size_t>(o)] = v;
    for (const auto& [i, v] : cgram_queue_) cgram[static_cast<std::size_t>(i)] = v;
    vram_queue_.clear();
    cgram_queue_.clear();
}

void FieldScene::cycle_to_cgram(const CycleSlot& s, int a, int b, bool queued) {
    // CGRAM[first ..] = Puffer[first + b ..] (a Farben), dahinter Puffer[first ..] (b Farben), $90D5EB.
    auto put = [&](int i, std::uint16_t v) {
        if (queued) cgram_queue_.emplace_back(i & 0xFF, v);
        else cgram[static_cast<std::size_t>(i & 0xFF)] = v;
    };
    for (int k = 0; k < a; ++k) put(s.first + k, palette[static_cast<std::size_t>((s.first + b + k) & 0xFF)]);
    for (int k = 0; k < b; ++k) put(s.first + a + k, palette[static_cast<std::size_t>((s.first + k) & 0xFF)]);
}

void FieldScene::scroll_registers() {
    const std::uint16_t cx = static_cast<std::uint16_t>(cam_x_), cy = static_cast<std::uint16_t>(cam_y_);
    hofs[0] = hofs[1] = cx;
    vofs[0] = vofs[1] = static_cast<std::uint16_t>(cy - 1);
    const int mode = room_.header[8];
    if (mode == 2 || mode == 3) {  // $909B7A (BG1) bzw. $909B93 (BG2) mit Parallaxe, die andere Ebene folgt der Kamera
        const Parallax& p = parallax;
        const std::uint16_t h = static_cast<std::uint16_t>(
            ppu_mul_high(static_cast<std::uint16_t>(((cx - p.sub_x) << 4) + p.base), static_cast<std::uint8_t>(p.mul_x)) + p.add_x);
        const std::uint16_t v = static_cast<std::uint16_t>(
            ppu_mul_high(static_cast<std::uint16_t>(((cy - p.sub_y) << 4) + p.base), static_cast<std::uint8_t>(p.mul_y)) + p.add_y - 1);
        const int layer = mode == 2 ? 0 : 1;
        hofs[layer] = h;
        vofs[layer] = v;
    }
}

void FieldScene::set_camera_full(int x, int y) {
    cam_x_ = x;
    cam_y_ = y;
    scroll_registers();
    fill_tilemaps();
}

void FieldScene::fill_tilemaps() {
    // $90937E/$9093AF: Tilemap löschen (Füllwort $808000 = 0), dann 15 Zeilen zu 17 Einträgen ab der Kamerazelle.
    for (int layer = 0; layer < 2; ++layer) {
        const int col = (hofs[layer] & 0x0FF0) >> 4;
        const int row = (static_cast<std::uint16_t>(vofs[layer] + 1) & 0x0FF0) >> 4;
        stream_col[layer] = col;
        stream_row[layer] = row;
        for (int i = 0; i < 0x400; ++i) put_tilemap(layer, i, 0, false);
        std::uint32_t row_start = static_cast<std::uint32_t>((col + room_.width * (row & 0xFF)) * 2);
        int addr = ((row & 0x1F) << 5) | (col & 0x1F);
        const int wrap = std::max(0, (col & 0x1F) - 32 + columns_);
        const int before = columns_ - wrap;
        for (int r = 0; r < 15; ++r) {
            std::uint32_t x_byte = row_start;
            for (int k = 0; k < before; ++k, x_byte += 2) put_tilemap(layer, addr + k, cell_word(layer, x_byte), false);
            for (int k = 0; k < wrap; ++k, x_byte += 2) put_tilemap(layer, (addr & ~0x1F) + k, cell_word(layer, x_byte), false);
            addr = (addr + 32) & 0x3FF;
            row_start += static_cast<std::uint32_t>(room_.width * 2);
        }
    }
}

void FieldScene::set_camera(int x, int y) {
    cam_x_ = x;
    cam_y_ = y;
    scroll_registers();
    stream_tilemaps();
}

void FieldScene::stream_tilemaps() {
    // $9098FF: je Ebene höchstens eine neue Zeile (zuerst) und eine neue Spalte, über die ganzen WRAM-Puffer.
    for (int layer = 0; layer < 2; ++layer) {
        const int col = hofs[layer] >> 4;
        const int dx = static_cast<std::int16_t>(col - stream_col[layer]);
        stream_col[layer] = col;
        const int row = static_cast<std::uint16_t>(vofs[layer] + 1) >> 4;
        const int dy = static_cast<std::int16_t>(row - stream_row[layer]);
        stream_row[layer] = row;
        if (dy != 0) {
            const int r = dy > 0 ? row + 14 : row;
            std::uint32_t x_byte = static_cast<std::uint32_t>((col + room_.width * (r & 0xFF)) * 2);
            auto& buf = row_buffer[static_cast<std::size_t>(layer)];
            int i = col & 0x1F;
            for (int k = 0; k < columns_; ++k, x_byte += 2, i = (i + 1) & 31) buf[static_cast<std::size_t>(i)] = cell_word(layer, x_byte);
            for (int k = 0; k < 32; ++k) put_tilemap(layer, ((r & 0x1F) << 5) + k, buf[static_cast<std::size_t>(k)], true);
        }
        if (dx != 0) {
            const int c = dx > 0 ? col + columns_ - 1 : col;
            std::uint32_t x_byte = static_cast<std::uint32_t>((c + room_.width * (row & 0xFF)) * 2);
            auto& buf = col_buffer[static_cast<std::size_t>(layer)];
            int i = row & 0x1F;
            for (int k = 0; k < 15; ++k, x_byte += static_cast<std::uint32_t>(room_.width * 2), i = (i + 1) & 31)
                buf[static_cast<std::size_t>(i)] = cell_word(layer, x_byte);
            for (int k = 0; k < 32; ++k) put_tilemap(layer, (c & 0x1F) + 32 * k, buf[static_cast<std::size_t>(k)], true);
        }
    }
}

void FieldScene::load_anim_graphic(int channel, int frame, bool queued) {
    const AnimChannel& ch = room_.anims[static_cast<std::size_t>(channel)];
    if (ch.frames.empty()) return;
    const AnimFrame& fr = ch.frames[static_cast<std::size_t>(frame) % ch.frames.size()];
    const int c = slot_chr(room_.anim_first_slot + channel);
    // Zwei DMAs zu 64 Byte: Zeichen c, c+1 und c+16, c+17 ($90A249).
    for (int i = 0; i < 128; ++i) {
        const int o = kChrByte + (i < 64 ? c * 32 + i : (c + 16) * 32 + i - 64);
        if (queued) vram_queue_.emplace_back(o, fr.chars[static_cast<std::size_t>(i)]);
        else vram[static_cast<std::size_t>(o)] = fr.chars[static_cast<std::size_t>(i)];
    }
}

void FieldScene::tick_animation() {
    // $90A1B9: Zeitzähler je Kanal herunter; läuft er unter 0, kommt das nächste Bild. Höchstens 10 Bildwechsel je
    // Takt, danach zählen die übrigen Kanäle nur noch herunter ($90A278).
    const int n = static_cast<int>(anim.size());
    int budget = 10;
    int x = 0;
    for (; x < n; ++x) {
        AnimState& st = anim[static_cast<std::size_t>(x)];
        if (st.count == 0) continue;
        st.timer = static_cast<std::int8_t>(st.timer - 1);
        if (st.timer >= 0) continue;
        const AnimChannel& ch = room_.anims[static_cast<std::size_t>(x)];
        const int frames = static_cast<int>(ch.frames.size());
        st.frame = static_cast<std::uint8_t>(st.frame + 1 == frames ? 0 : st.frame + 1);
        st.timer = static_cast<std::int8_t>(st.timer + (frames ? ch.frames[st.frame].ticks : 0));
        if (st.count != 0xFF) --st.count;
        load_anim_graphic(x, st.frame, true);
        if (--budget == 0) {
            ++x;
            break;
        }
    }
    if (budget == 0)
        for (; x < n; ++x)
            if (anim[static_cast<std::size_t>(x)].count != 0)
                anim[static_cast<std::size_t>(x)].timer = static_cast<std::int8_t>(anim[static_cast<std::size_t>(x)].timer - 1);
}

namespace {
// Ein Schritt eines Farbzyklus vor bzw. zurück ($90D5B9).
void cycle_step(std::int8_t speed, std::uint8_t& a, std::uint8_t& b) {
    if (speed > 0) {
        ++a;
        if (--b == 0) {
            b = a;
            a = 0;
        }
    } else {
        ++b;
        if (--a == 0) {
            a = b;
            b = 0;
        }
    }
}
void cycle_unstep(std::int8_t speed, std::uint8_t& a, std::uint8_t& b) {
    if (speed > 0) {
        if (a == 0) {
            a = static_cast<std::uint8_t>(b - 1);
            b = 1;
        } else {
            --a;
            ++b;
        }
    } else {
        if (b == 0) {
            b = static_cast<std::uint8_t>(a - 1);
            a = 1;
        } else {
            ++a;
            --b;
        }
    }
}
}  // namespace

void FieldScene::tick_palettes() {
    // $90D582: Plätze 31 bis 0 paarweise; ein Platz dreht seinen Farbabschnitt alle |speed| Takte um eins.
    for (int x = 30; x >= 0; x -= 2) {
        for (int j = 0; j < 2; ++j) {
            CycleSlot& s = cycles[static_cast<std::size_t>(x + j)];
            if (s.speed == 0) continue;
            if (--s.counter != 0) continue;
            s.counter = static_cast<std::uint8_t>(s.speed > 0 ? s.speed : -s.speed);
            cycle_step(s.speed, s.a, s.b);
            cycle_to_cgram(s, s.a, s.b, true);
        }
    }
}

void FieldScene::restore_from_wram(const std::vector<std::uint8_t>& w) {
    if (w.size() < 0x10000) return;
    auto u8 = [&](std::size_t a) { return w[a]; };
    auto u16 = [&](std::size_t a) { return static_cast<std::uint16_t>(w[a] | w[a + 1] << 8); };
    if (w.size() >= 0x20000) grid_.assign(w.begin() + 0x10000, w.begin() + 0x20000);  // Bank $7F samt Skriptänderungen
    cam_x_ = u16(0x0059);
    cam_y_ = u16(0x005B);
    parallax.mul_x = u8(0x22FA);
    parallax.mul_y = u8(0x22FB);
    parallax.sub_x = u16(0x2417);
    parallax.sub_y = u16(0x2419);
    parallax.base = u16(0x0F3A);
    parallax.add_x = u16(0x241B);
    parallax.add_y = u16(0x241D);
    scroll_registers();
    vram_queue_.clear();
    cgram_queue_.clear();
    // Was der letzte Takt geändert hat, steht noch in der Warteschlange: ein Kanal, dessen Bild noch in der VRAM-
    // DMA-Warteschlange des NMI wartet (8-Byte-Einträge ab $013F, Ziel-Wortadresse bei +4, Leseindex $013B,
    // Schreibindex $013D; $808650 schreibt, $8083DD liest), zeigt im VRAM noch das Bild davor; ein Zyklus, der
    // gerade gedreht hat (Zähler = |speed|), in der CGRAM noch die Drehung davor.
    std::vector<int> pending;  // VRAM-Wortadressen
    for (std::size_t i = u16(0x013B) & 0x1F8u; i != (u16(0x013D) & 0x1F8u); i = (i + 8) & 0x1F8u)
        pending.push_back(u16(0x0143 + i));
    for (std::size_t x = 0; x < anim.size(); ++x) {
        AnimState& st = anim[x];
        st.timer = static_cast<std::int8_t>(u8(0x5018 + x));
        st.frame = u8(0x4FE6 + x);
        st.count = u8(0x504A + x);
        const auto& frames = room_.anims[x].frames;
        if (frames.empty()) continue;
        const int word = (kChrByte + slot_chr(room_.anim_first_slot + static_cast<int>(x)) * 32) / 2;
        const bool just = std::find(pending.begin(), pending.end(), word) != pending.end();
        if (just) {
            load_anim_graphic(static_cast<int>(x), st.frame == 0 ? static_cast<int>(frames.size()) - 1 : st.frame - 1, false);
            load_anim_graphic(static_cast<int>(x), st.frame, true);
        } else {
            load_anim_graphic(static_cast<int>(x), st.frame, false);
        }
    }
    for (std::size_t x = 0; x < 32; ++x) {
        CycleSlot& s = cycles[x];
        s.first = u8(0x1374 + x);
        s.a = u8(0x1394 + x);
        s.b = u8(0x13B4 + x);
        s.speed = static_cast<std::int8_t>(u8(0x13D4 + x));
        s.counter = u8(0x13F4 + x);
        if (s.speed == 0) continue;
        if (s.counter == (s.speed > 0 ? s.speed : -s.speed)) {
            std::uint8_t a = s.a, b = s.b;
            cycle_unstep(s.speed, a, b);
            cycle_to_cgram(s, a, b, false);
            cycle_to_cgram(s, s.a, s.b, true);
        } else {
            cycle_to_cgram(s, s.a, s.b, false);
        }
    }
    stream_col[0] = u16(0x0F92);
    stream_row[0] = u16(0x0F8E);
    stream_col[1] = u16(0x0F9A);
    stream_row[1] = u16(0x0F96);
    const std::size_t rows[2] = {0x097A, 0x09BA}, cols[2] = {0x08FA, 0x093A};
    for (std::size_t l = 0; l < 2; ++l)
        for (std::size_t k = 0; k < 32; ++k) {
            row_buffer[l][k] = u16(rows[l] + 2 * k);
            col_buffer[l][k] = u16(cols[l] + 2 * k);
        }
}

void FieldScene::write(PpuState& s) const {
    std::copy(vram.begin(), vram.begin() + 0x1000, s.vram.begin());
    std::copy(vram.begin() + kChrByte, vram.begin() + kChrByte + 0x8000, s.vram.begin() + kChrByte);
    for (std::size_t i = 16; i < 128; ++i) s.cgram[i] = cgram[i];
    PpuRegs& r = s.regs;
    r.bgmode = 0x39;  // Mode 1, BG3-Priorität, BG1 und BG2 mit 16x16-Kacheln
    r.bgsc[0] = 0x00;
    r.bgsc[1] = 0x04;
    r.bg12nba = 0x22;
    for (std::size_t i = 0; i < 2; ++i) {
        r.hofs[i] = hofs[i] & 0x3FF;  // die PPU übernimmt 10 Bit (Werte nach den Schreib-Latches, ppu.h)
        r.vofs[i] = vofs[i] & 0x3FF;
    }
    r.tm = room_.header[4];
    r.ts = room_.header[5];
    r.cgadsub = room_.header[6];
    r.cgwsel = room_.header[7];
    if (!hud_) return;
    std::copy(hud_->chars.begin(), hud_->chars.end(), s.vram.begin() + 0x3E90);
    for (std::size_t i = 0; i < 8; ++i) s.cgram[8 + i] = hud_->colors[i];
    for (const auto& [idx, v] : hud_cells_) {
        s.vram[0x1000 + 2 * static_cast<std::size_t>(idx)] = static_cast<std::uint8_t>(v);
        s.vram[0x1000 + 2 * static_cast<std::size_t>(idx) + 1] = static_cast<std::uint8_t>(v >> 8);
    }
    r.bgsc[2] = 0x08;  // BG3-Tilemap Wort $0800, 32x32
    r.bg34nba = 0x00;  // BG3-Zeichen ab Wort $0000 (die HUD-Zeichen $3E9-$3FE liegen unter $4000)
    r.hofs[2] = 0;     // Schatten $0116/$0118 im Feld: 0 und $FFFF
    r.vofs[2] = 0x3FF;
    r.tm |= 0x04;
}

HudAssets read_hud_assets(std::span<const std::uint8_t> rom) {
    // HiROM: $C4:3D44 liegt in der Datei bei 0x043D44, $CF:8000 bei 0x0F8000.
    auto u16 = [&](std::size_t o) { return static_cast<std::uint16_t>(rom[o] | rom[o + 1] << 8); };
    HudAssets h;
    h.chars.assign(rom.begin() + 0x043D44, rom.begin() + 0x043D44 + 0x150);
    for (std::size_t i = 0; i < 8; ++i) h.colors[i] = u16(0x043EA4 + 2 * i);
    for (std::size_t i = 0; i < 30; ++i) h.box[i] = u16(0x0F8000 + 2 * i);
    return h;
}

void FieldScene::draw_hud(const HudAssets& hud, int col, int row, int hp, int max_hp) {
    hud_ = hud;
    std::array<std::uint16_t, 30> box = hud.box;
    for (int i = 11; i < 19; ++i) box[static_cast<std::size_t>(i)] = 0x2BFF;  // Mittelzeile wie in den Prüfpunkten
    auto digits = [](int v) {
        std::vector<std::uint16_t> d;
        do {
            d.insert(d.begin(), static_cast<std::uint16_t>(0x2BEC + v % 10));  // Ziffer 0 ist Zeichen $3EC
            v /= 10;
        } while (v > 0);
        return d;
    };
    // Obere Zeile ab Spalte 2: sieben Plätze, vorbelegt mit der Kante $2BE9; hp endet vor Platz 3 ("/" $2BF8).
    const auto h = digits(hp), m = digits(max_hp);
    for (std::size_t i = 0; i < h.size() && i < 3; ++i) box[2 + 3 - h.size() + i] = h[i];
    box[5] = 0x2BF8;
    for (std::size_t i = 0; i < m.size() && i < 3; ++i) box[6 + i] = m[i];
    hud_cells_.clear();
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 10; ++c)
            hud_cells_.emplace_back(((row + r) & 31) * 32 + ((col + c) & 31), box[static_cast<std::size_t>(r * 10 + c)]);
}

}  // namespace evermore

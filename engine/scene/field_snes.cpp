#include "scene/field_snes.h"
#include "re/cpp17.h"

#include <algorithm>
#include <stdexcept>

#include "core/bytes.h"
#include "script/memory.h"

namespace evermore {
namespace {

constexpr int kChrByte = 0x4000;               // BG-Zeichen im VRAM
constexpr int kMapWord[2] = {0x0000, 0x0400};  // Tilemaps BG1, BG2 (Wortadressen, BGnSC $00 und $04)
constexpr int kHudMapByte = 0x1000;            // BG3-Tilemap (BG3SC $08)
constexpr int kHudCharByte = 0x3E90;           // HUD-Zeichen $3E9 (BG3-Zeichenbasis Wort $0000, 2 bpp)
constexpr int kColumns = 17;                   // $0FAE im Feld
constexpr int kRows = 15;
// Kartenansicht ohne Skripte (write_view): keine Austastung bei voller Helligkeit, Sprites unter dem Bild (Y $F0),
// auf den Schirmen nur BG1 und BG2.
constexpr std::uint8_t kViewInidisp = 0x0F;
constexpr std::size_t kOamSprites = 128;
constexpr std::uint8_t kSpriteOffscreenY = 0xF0;
constexpr std::uint8_t kScreenBg12 = 0x03;
constexpr int kStampBudget = 10;  // $1170, vom NMI je Bild gesetzt ($808427)

constexpr std::size_t kHudChars = 0x043D44;   // $C4:3D44
constexpr std::size_t kHudColors = 0x043EA4;  // $C4:3EA4
constexpr std::size_t kHudBox = 0x0F8000;     // $CF:8000
constexpr std::uint16_t kHudDigitZero = 0x2BEC, kHudSlash = 0x2BF8, kHudBarRow = 0x2BFF;

// WRAM-Adressen der SNES-Ausgabe (Versatz im 128-KB-Abzug).
constexpr std::size_t kWramBank7F = 0x10000;
constexpr std::size_t kLzssRing = 0xA000;      // $7F:A000
constexpr std::size_t kGraphicList = 0xC300;   // $7F:C300
constexpr std::size_t kWindowMirror = 0xC800;  // $7F:C800, Spiegel der BG3-Tilemap
constexpr std::size_t kWindowMirrorBytes = 0x800;
constexpr std::size_t kWramStreamCol[2] = {0x0F92, 0x0F9A}, kWramStreamRow[2] = {0x0F8E, 0x0F96};
constexpr std::size_t kWramRowBuffer[2] = {0x097A, 0x09BA}, kWramColBuffer[2] = {0x08FA, 0x093A};
constexpr std::size_t kWramDmaRead = 0x013B, kWramDmaWrite = 0x013D, kWramDmaEntries = 0x013F;

// Was der Kartenlader in Bank $7F schreibt (siehe FieldCarry).
void load_bank7f(const Room& room, std::vector<std::uint8_t>& bank) {
    bank.resize(0x10000, 0);
    auto put = [&](std::size_t a, std::uint16_t v) {
        bank[a & 0xFFFF] = static_cast<std::uint8_t>(v);
        bank[(a + 1) & 0xFFFF] = static_cast<std::uint8_t>(v >> 8);
    };
    const std::size_t base = room.grid.size() * 2;
    for (std::size_t i = 0; i < room.grid.size(); ++i) put(2 * i, room.grid[i]);
    for (std::size_t k = 0; k < room.stamps.size(); ++k) {
        const std::uint16_t w[4] = {room.stamps[k].bg1, room.stamps[k].bg2, room.stamps[k].collision, 0};
        for (std::size_t j = 0; j < 4; ++j) put(base + 8 * k + 2 * j, w[j]);
    }
    // Der Rastercodec belegt den nächsten freien Satz vor: alle vier Wörter zeigen auf ihn selbst (Mesen-Abzüge).
    const std::size_t self = base + 8 * room.stamps.size();
    for (std::size_t j = 0; j < 4; ++j) put(self + 2 * j, static_cast<std::uint16_t>(self));
    // Ring $7FA000 des LZSS-Entpackers (4 KB): erst die Grafikliste aus Block 1 als Differenzen, darüber Block 3;
    // $90A0E5 schreibt die Grafik-IDs von Bild 0 der Kanäle an den Anfang. $7FC300: die Grafikliste als Summen.
    // Gemessen an Karte 97 (WRAM-Abzüge der Titelszene). Raster und Stempel enden in allen 127 Karten unter $8000
    // (größte: Karte 101 bis $7FB0), der Ring überlappt sie also nie.
    const std::size_t block1 = room.graphics.size() - room.anims.size();
    std::uint16_t prev = 0;
    for (std::size_t k = 0; k < block1; ++k) {
        const auto delta = static_cast<std::uint16_t>(room.graphics[k] - prev);
        prev = room.graphics[k];
        bank[kLzssRing + ((2 * k) & 0xFFF)] = static_cast<std::uint8_t>(delta);
        bank[kLzssRing + ((2 * k + 1) & 0xFFF)] = static_cast<std::uint8_t>(delta >> 8);
    }
    for (std::size_t i = 0; i < room.planar.size(); ++i) bank[kLzssRing + (i & 0xFFF)] = room.planar[i];
    for (std::size_t c = 0; c < room.anims.size(); ++c)
        put(kLzssRing + 2 * c, room.anims[c].frames.empty() ? 0 : room.anims[c].frames[0].graphic);
    for (std::size_t k = 0; k < block1; ++k) put(kGraphicList + 2 * k, room.graphics[k]);
}

constexpr std::uint16_t kEmptyStamp = 0xE800;
bool empty_word(std::uint16_t w) {
    return w == 0 || w == kEmptyStamp;
}

// Scrollwerte im Format der PPU: die PPU zeigt in Zeile 0 die Bildzeile vofs + 1.
std::uint16_t hofs(const Field& f, std::size_t layer) {
    return f.layer_x[layer];
}
std::uint16_t vofs(const Field& f, std::size_t layer) {
    return static_cast<std::uint16_t>(f.layer_y[layer] - 1);
}

// Das Register der PPU (10 Bit) als Wert in der Nähe von ref: das Bild der Mitte kommt aus dem Register, das der
// Streifen aus der Karte; zeigen beide auf verschiedene Stellen (Kamera hat sich seit dem Bild bewegt), müssen die
// Streifen trotzdem dort anschließen, wo die Mitte aufhört.
int near_scroll(int ref, std::uint16_t reg) {
    const int delta = (reg - ref) & 0x3FF;
    return ref + (delta >= 0x200 ? delta - 0x400 : delta);
}

// Wartet für den Abschnitt eines Farbzyklus noch ein Upload in der CGRAM-Warteschlange des NMI (7-Byte-Einträge ab
// $1294, CGRAM-Adresse bei +3, Leseindex $1292, Schreibindex $1290; $8085FA schreibt)?
bool color_upload_pending(evermore::span<const std::uint8_t> w, const Field::CycleSlot& s) {
    constexpr std::size_t kEntries = 0x1294, kEntry = 7, kRing = 32 * kEntry;
    std::size_t i = read_u16(w, script::kColorQueueRead) % kRing;
    for (std::size_t n = 0; n < kRing / kEntry && i != read_u16(w, script::kColorQueueWrite);
         ++n, i = (i + kEntry) % kRing) {
        const int at = w[kEntries + i + 3];
        if (at >= s.first && at < s.first + s.a + s.b) return true;
    }
    return false;
}

}  // namespace

HudAssets read_hud_assets(evermore::span<const std::uint8_t> rom) {
    HudAssets h;
    const std::size_t need =
        std::max({kHudChars + 0x150, kHudColors + 2 * h.colors.size(), kHudBox + 2 * h.box.size()});
    if (rom.size() < need) throw std::runtime_error("ROM zu kurz für die HUD-Daten ($C4:3D44, $C4:3EA4, $CF:8000)");
    h.chars.assign(rom.begin() + kHudChars, rom.begin() + kHudChars + 0x150);
    for (std::size_t i = 0; i < h.colors.size(); ++i) h.colors[i] = read_u16(rom, kHudColors + 2 * i);
    for (std::size_t i = 0; i < h.box.size(); ++i) h.box[i] = read_u16(rom, kHudBox + 2 * i);
    return h;
}

std::array<std::uint16_t, 30> hud_frame(const HudAssets& hud) {
    std::array<std::uint16_t, 30> box = hud.box;
    std::fill(box.begin() + 11, box.begin() + 19, kHudBarRow);
    return box;
}

std::array<std::uint16_t, 30> hud_box(const HudAssets& hud, int hp, int max_hp) {
    std::array<std::uint16_t, 30> box = hud_frame(hud);
    auto digits = [](int v) {
        std::vector<std::uint16_t> d;
        do {
            d.insert(d.begin(), static_cast<std::uint16_t>(kHudDigitZero + v % 10));
            v /= 10;
        } while (v > 0);
        return d;
    };
    // Obere Zeile ab Spalte 2: sieben Plätze, vorbelegt mit der Kante; hp endet vor Platz 3, dort steht "/".
    // Die Anzeige hat drei Stellen je Wert, geprüft sind ein- bis dreistellige Werte (Orakel). Ob das Spiel mehr
    // erreicht, ist nicht verifiziert; begrenzt, damit nie außerhalb des Kastens geschrieben wird.
    hp = re::clamp(hp, 0, 999);
    max_hp = re::clamp(max_hp, 0, 999);
    const auto h = digits(hp), m = digits(max_hp);
    for (std::size_t i = 0; i < h.size() && i < 3; ++i) box[2 + 3 - h.size() + i] = h[i];
    box[5] = kHudSlash;
    for (std::size_t i = 0; i < m.size() && i < 3; ++i) box[6 + i] = m[i];
    return box;
}

std::array<std::uint16_t, 8> hud_charge_entries(bool solid, int percent) {
    constexpr std::uint16_t kEdge = 0x2BE9, kOpen = 0x2BF6, kClose = 0x2BF7;
    std::array<std::uint16_t, 8> row = {kEdge, kOpen, kEdge, kEdge, kEdge, kEdge, kClose, kEdge};
    if (solid) {
        row.fill(kHudBarRow);
        return row;
    }
    int rest = re::clamp(percent, 0, 999);
    for (std::size_t at = 5; at >= 3; --at) {
        row[at] = static_cast<std::uint16_t>(kHudDigitZero + rest % 10);
        rest /= 10;
        if (rest == 0) break;
    }
    return row;
}

FieldSnes::FieldSnes(const Field& field, FieldCarry carry, evermore::span<const std::uint8_t> vram_before)
    : row_buffer(carry.row_buffer),
      col_buffer(carry.col_buffer),
      room_(field.room()),
      bank7f_(std::move(carry.bank7f)) {
    load_bank7f(room_, bank7f_);
    if (vram_before.size() == vram.size()) {
        // Der Lader entpackt Block 3 über VRAM $4000 und lädt dann nur die Slots; dazwischen bleibt Block 3 und
        // davor der alte Inhalt stehen ($9091E2, Titelszene Bilder 507-1636).
        std::copy(vram_before.begin(), vram_before.end(), vram.begin());
        const std::size_t np = std::min<std::size_t>(room_.planar.size(), 0x8000);
        std::copy_n(room_.planar.begin(), np, vram.begin() + kChrByte);
        load_graphic_slots();
    } else {
        const std::size_t n = std::min<std::size_t>(room_.chars.size(), 0x8000);
        std::copy_n(room_.chars.begin(), n, vram.begin() + kChrByte);
    }
    cgram = field.colors;
    synced_colors_ = field.colors;
    shown_frame_.assign(field.anim.size(), 0);  // room.chars enthält Bild 0 jedes Kanals
}

// Je Grafikslot vier 8x8-Zeichen ($909350).
void FieldSnes::load_graphic_slots() {
    constexpr int kQuad[4] = {0, 1, 16, 17};
    for (std::size_t slot = 0; slot < room_.graphics.size() && slot < 256; ++slot)
        for (const int q : kQuad) {
            const auto t = static_cast<std::size_t>(slot_chr(static_cast<int>(slot)) + q) * 32;
            if (t + 32 <= room_.chars.size()) std::copy_n(room_.chars.begin() + t, 32, vram.begin() + kChrByte + t);
        }
}

void FieldSnes::reload(const Field& field, evermore::span<const std::uint8_t> menu_vram) {
    if (menu_vram.size() == vram.size()) std::copy_n(menu_vram.begin() + kChrByte, 0x8000, vram.begin() + kChrByte);
    load_graphic_slots();
    for (std::size_t x = 0; x < field.anim.size() && x < shown_frame_.size(); ++x) {
        load_anim_graphic(field, x, field.anim[x].frame, false);
        shown_frame_[x] = field.anim[x].frame;
    }
    vram_queue_.clear();
    word_queue_.clear();
    cgram_queue_.clear();
    fill(field);
}

void FieldSnes::clear_for_flight() {
    std::fill(vram.begin(), vram.end(), std::uint8_t{0});
    std::fill(cgram.begin() + 16, cgram.end(), std::uint16_t{0});
    vram_queue_.clear();
    word_queue_.clear();
    cgram_queue_.clear();
}

void FieldSnes::set_window_mirror(evermore::span<const std::uint8_t> rows) {
    std::copy_n(rows.begin(), std::min(rows.size(), kWindowMirrorBytes), bank7f_.begin() + kWindowMirror);
}

void FieldSnes::sync_grid(const Field& field) {
    for (std::size_t i = 0; i < field.cells.size(); ++i) write_u16(bank7f_, 2 * i, field.cells[i]);
}

std::uint16_t FieldSnes::bank_word(std::uint32_t byte) const {
    return static_cast<std::uint16_t>(bank7f_[byte & 0xFFFF] | bank7f_[(byte + 1) & 0xFFFF] << 8);
}

std::uint16_t FieldSnes::cell_word(int layer, std::uint32_t cell_byte) const {
    return bank_word(static_cast<std::uint32_t>(bank_word(cell_byte)) + static_cast<std::uint32_t>(2 * layer));
}

void FieldSnes::put_tilemap(int layer, int index, std::uint16_t v, bool queued) {
    const int o = (kMapWord[layer] + (index & 0x3FF)) * 2;
    if (queued) {
        vram_queue_.emplace_back(o, static_cast<std::uint8_t>(v));
        vram_queue_.emplace_back(o + 1, static_cast<std::uint8_t>(v >> 8));
        return;
    }
    write_u16(vram, static_cast<std::size_t>(o), v);
}

void FieldSnes::nmi() {
    // $8083DD: DMA-Warteschlange, dann $808422 die Wörter der Objektstempel; CGRAM über $808393.
    for (const auto& kv : vram_queue_) {
        const auto& o = kv.first;
        const auto& v = kv.second;
        vram[static_cast<std::size_t>(o)] = v;
    }
    for (const auto& kv : word_queue_) {
        const auto& w = kv.first;
        const auto& v = kv.second;
        write_u16(vram, static_cast<std::size_t>(w) * 2, v);
    }
    for (const auto& kv : cgram_queue_) {
        const auto& i = kv.first;
        const auto& v = kv.second;
        cgram[static_cast<std::size_t>(i)] = v;
    }
    vram_queue_.clear();
    word_queue_.clear();
    cgram_queue_.clear();
    stamp_budget_ = kStampBudget;
}

void FieldSnes::fill(const Field& field) {
    // $90937E/$9093AF: Tilemap löschen (Füllwort $808000 = 0), dann 15 Zeilen zu 17 Einträgen ab der Kamerazelle,
    // ohne Prüfung des Kartenrands (dahinter liest das Spiel Bank $7F weiter, siehe FieldCarry).
    sync_grid(field);
    for (int layer = 0; layer < 2; ++layer) {
        const auto l = static_cast<std::size_t>(layer);
        const int col = (hofs(field, l) & 0x0FF0) >> 4;
        const int row = (static_cast<std::uint16_t>(vofs(field, l) + 1) & 0x0FF0) >> 4;
        stream_col[l] = col;
        stream_row[l] = row;
        for (int i = 0; i < 0x400; ++i) put_tilemap(layer, i, 0, false);
        auto row_start = static_cast<std::uint32_t>((col + room_.width * (row & 0xFF)) * 2);
        int addr = ((row & 0x1F) << 5) | (col & 0x1F);
        const int wrap = std::max(0, (col & 0x1F) - 32 + kColumns);
        for (int r = 0; r < kRows; ++r) {
            std::uint32_t x_byte = row_start;
            for (int k = 0; k < kColumns - wrap; ++k, x_byte += 2)
                put_tilemap(layer, addr + k, cell_word(layer, x_byte), false);
            for (int k = 0; k < wrap; ++k, x_byte += 2)
                put_tilemap(layer, (addr & ~0x1F) + k, cell_word(layer, x_byte), false);
            addr = (addr + 32) & 0x3FF;
            row_start += static_cast<std::uint32_t>(room_.width * 2);
        }
    }
}

void FieldSnes::write_strip(const Field& field, PpuState& s, int shift) const {
    for (std::size_t layer = 0; layer < 2; ++layer) {
        const int x = near_scroll(hofs(field, layer), s.regs.hofs[layer]) + shift;
        const int y = near_scroll(field.layer_y[layer] - 1, s.regs.vofs[layer]) + 1;
        const int col0 = x >= 0 ? x >> 4 : -((-x + 15) >> 4), row0 = y >> 4;
        const auto base = static_cast<std::size_t>(kMapWord[layer]);
        for (std::size_t i = 0; i < 0x400; ++i) write_u16(s.vram, (base + i) * 2, 0);
        for (int r = 0; r < kRows + 1; ++r) {
            for (int k = 0; k < kColumns + 1; ++k) {
                const int cx = col0 + k, cy = row0 + r;
                if (cx < 0 || cy < 0 || cx >= room_.width || cy >= room_.height) continue;
                const auto cell = static_cast<std::uint32_t>((cx + room_.width * cy) * 2);
                const auto index = static_cast<std::size_t>(((cy & 0x1F) << 5) | (cx & 0x1F));
                write_u16(s.vram, (base + index) * 2, cell_word(static_cast<int>(layer), cell));
            }
        }
        s.regs.hofs[layer] = static_cast<std::uint16_t>((s.regs.hofs[layer] + shift) & 0x3FF);
    }
    // Das HUD (BG3) gehört zur Mitte; die Figuren eines Streifens setzt der Aufrufer.
    s.regs.tm = static_cast<std::uint8_t>(s.regs.tm & ~0x04);
    s.regs.ts = static_cast<std::uint8_t>(s.regs.ts & ~0x04);
}

// Beide Ebenen leer in den Zeilen des Sichtfelds (Wort 0 oder $E800, der leere Stempel mit Priorität).
bool FieldSnes::blank_column(int cx, int row0) const {
    for (int r = 0; r < kRows + 1; ++r) {
        const int cy = row0 + r;
        if (cy < 0 || cy >= room_.height) continue;
        const auto cell = static_cast<std::uint32_t>((cx + room_.width * cy) * 2);
        if (!empty_word(cell_word(0, cell)) || !empty_word(cell_word(1, cell))) return false;
    }
    return true;
}

WideRoom FieldSnes::room_around(int view_x, int view_y) const {
    // Die Grenzen werden ab der Bildmitte gesucht: ab dem Rand gesucht spränge die Breite um eine Zelle, sobald eine
    // leere Spalte ins Sichtfeld rückt (#3981). Die Mitte zeigt sie weiter, die Seiten enden an ihr.
    const int row0 = view_y >> 4;
    const int centre = std::min((view_x + kSnesWidth / 2) >> 4, room_.width - 1);
    WideRoom room;
    int c = centre;
    while (c >= 0 && !blank_column(c, row0)) --c;
    room.left = std::max(0, view_x - (c + 1) * 16);  // ohne leere Spalte: bis zum Kartenrand
    c = std::max(0, centre);
    while (c < room_.width && !blank_column(c, row0)) ++c;
    room.right = std::max(0, c * 16 - (view_x + kSnesWidth));
    return room;
}

void FieldSnes::stream(const Field& field) {
    // $9098FF: je Ebene höchstens eine neue Zeile (zuerst) und eine neue Spalte, immer über die ganzen WRAM-Puffer.
    sync_grid(field);
    for (int layer = 0; layer < 2; ++layer) {
        const auto l = static_cast<std::size_t>(layer);
        const int col = hofs(field, l) >> 4;
        const int dx = static_cast<std::int16_t>(col - stream_col[l]);
        stream_col[l] = col;
        const int row = static_cast<std::uint16_t>(vofs(field, l) + 1) >> 4;
        const int dy = static_cast<std::int16_t>(row - stream_row[l]);
        stream_row[l] = row;
        if (dy != 0) {
            const int r = dy > 0 ? row + kRows - 1 : row;
            auto x_byte = static_cast<std::uint32_t>((col + room_.width * (r & 0xFF)) * 2);
            auto& buf = row_buffer[l];
            for (int k = 0, i = col & 0x1F; k < kColumns; ++k, x_byte += 2, i = (i + 1) & 31)
                buf[static_cast<std::size_t>(i)] = cell_word(layer, x_byte);
            for (int k = 0; k < 32; ++k)
                put_tilemap(layer, ((r & 0x1F) << 5) + k, buf[static_cast<std::size_t>(k)], true);
        }
        if (dx != 0) {
            const int c = dx > 0 ? col + kColumns - 1 : col;
            auto x_byte = static_cast<std::uint32_t>((c + room_.width * (row & 0xFF)) * 2);
            auto& buf = col_buffer[l];
            for (int k = 0, i = row & 0x1F; k < kRows; ++k, i = (i + 1) & 31) {
                buf[static_cast<std::size_t>(i)] = cell_word(layer, x_byte);
                x_byte += static_cast<std::uint32_t>(room_.width * 2);
            }
            for (int k = 0; k < 32; ++k)
                put_tilemap(layer, (c & 0x1F) + 32 * k, buf[static_cast<std::size_t>(k)], true);
        }
    }
}

void FieldSnes::stamp(Field& field) {
    // $90A4AB: eine Zelle bekommt ein Tilemap-Wort, wenn sich das Kachelwort der Ebene ändert und die Zelle im
    // zuletzt gestreamten Fenster liegt; vor jeder Zelle hält der Stempel an, sobald das Budget negativ ist.
    auto may_continue = [&] { return stamp_budget_ >= 0; };
    auto changed = [&](int cell, std::uint16_t old, std::uint16_t now) {
        write_u16(bank7f_, 2 * static_cast<std::size_t>(cell), now);
        const int col = cell % room_.width, row = cell / room_.width;
        for (int layer = 0; layer < 2; ++layer) {
            const auto l = static_cast<std::size_t>(layer);
            const std::uint16_t before = bank_word(old + 2u * static_cast<unsigned>(layer));
            const std::uint16_t after = bank_word(now + 2u * static_cast<unsigned>(layer));
            const bool inside = row >= stream_row[l] && row < stream_row[l] + kRows && col >= stream_col[l] &&
                                col < stream_col[l] + kColumns;
            if (before == after || !inside) continue;
            word_queue_.emplace_back(kMapWord[layer] + ((col & 31) | (row & 31) << 5), after);
            --stamp_budget_;
        }
    };
    field.run_stamp(may_continue, changed);
}

void FieldSnes::load_anim_graphic(const Field& field, std::size_t channel, int frame, bool queued) {
    const AnimChannel& ch = field.room().anims[channel];
    if (ch.frames.empty()) return;
    const AnimFrame& fr = ch.frames[static_cast<std::size_t>(frame) % ch.frames.size()];
    const int c = slot_chr(room_.anim_first_slot + static_cast<int>(channel));
    // Zwei DMAs zu 64 Byte: Zeichen c, c+1 und c+16, c+17 ($90A249).
    for (int i = 0; i < 128; ++i) {
        const int o = kChrByte + (i < 64 ? c * 32 + i : (c + 16) * 32 + i - 64);
        if (queued) {
            vram_queue_.emplace_back(o, fr.chars[static_cast<std::size_t>(i)]);
        } else {
            vram[static_cast<std::size_t>(o)] = fr.chars[static_cast<std::size_t>(i)];
        }
    }
}

void FieldSnes::sync(const Field& field) {
    for (std::size_t x = 0; x < field.anim.size(); ++x) {
        if (field.anim[x].frame == shown_frame_[x]) continue;
        shown_frame_[x] = field.anim[x].frame;
        load_anim_graphic(field, x, field.anim[x].frame, true);
    }
    for (std::size_t i = 16; i < 128; ++i)
        if (field.colors[i] != synced_colors_[i]) cgram_queue_.emplace_back(static_cast<int>(i), field.colors[i]);
    synced_colors_ = field.colors;
}

void FieldSnes::queue_colors(int first, evermore::span<const std::uint16_t> colors) {
    for (std::size_t i = 0; i < colors.size() && first + i < cgram.size(); ++i)
        cgram_queue_.emplace_back(static_cast<int>(first + i), colors[i]);
}

void FieldSnes::latch_scroll(const Field& field) {
    latched_scroll_ = std::array<std::uint16_t, 4>{hofs(field, 0), vofs(field, 0), hofs(field, 1), vofs(field, 1)};
}

void FieldSnes::write(const Field& field, PpuState& s) const {
    std::copy_n(vram.begin(), 0x1000, s.vram.begin());
    std::copy_n(vram.begin() + kChrByte, 0x8000, s.vram.begin() + kChrByte);
    std::copy(cgram.begin() + 16, cgram.begin() + 128, s.cgram.begin() + 16);
    PpuRegs& r = s.regs;
    r.bgmode = 0x39;  // Mode 1, BG3-Priorität, BG1 und BG2 mit 16x16-Kacheln
    r.bgsc[0] = 0x00;
    r.bgsc[1] = 0x04;
    r.bg12nba = 0x22;
    for (std::size_t i = 0; i < 2; ++i) {
        r.hofs[i] = hofs(field, i) & 0x3FF;  // die PPU übernimmt 10 Bit (Werte nach den Schreib-Latches, ppu.h)
        r.vofs[i] = vofs(field, i) & 0x3FF;
        if (latched_scroll_) {
            r.hofs[i] = (*latched_scroll_)[2 * i] & 0x3FF;
            r.vofs[i] = (*latched_scroll_)[2 * i + 1] & 0x3FF;
        }
    }
    r.tm = room_.header[4];
    r.ts = room_.header[5];
    r.cgadsub = room_.header[6];
    r.cgwsel = room_.header[7];
    if (!field.hud.on || !hud_assets_) return;
    std::copy(hud_assets_->chars.begin(), hud_assets_->chars.end(), s.vram.begin() + kHudCharByte);
    std::copy(hud_assets_->colors.begin(), hud_assets_->colors.end(), s.cgram.begin() + 8);
    const auto box = hud_box(*hud_assets_, field.hud.hp, field.hud.max_hp);
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 10; ++x) {
            const int idx = ((field.hud.row + y) & 31) * 32 + ((field.hud.col + x) & 31);
            // 32x32-Tilemap und 30 Kästchenfelder.
            // NOLINTBEGIN(bugprone-misplaced-widening-cast)
            write_u16(s.vram, static_cast<std::size_t>(kHudMapByte + 2 * idx),
                      box[static_cast<std::size_t>(y * 10 + x)]);
            // NOLINTEND(bugprone-misplaced-widening-cast)
        }
    r.bgsc[2] = 0x08;  // BG3-Tilemap Wort $0800, 32x32
    r.bg34nba = 0x00;  // BG3-Zeichen ab Wort $0000 (die HUD-Zeichen $3E9-$3FD liegen unter $4000)
    r.hofs[2] = 0;     // Schatten $0116/$0118 im Feld: 0 und $FFFF
    r.vofs[2] = 0x3FF;
    r.tm |= 0x04;
}

void FieldSnes::write_view(const Field& field, PpuState& s) const {
    s = PpuState{};
    s.regs.inidisp = kViewInidisp;
    for (std::size_t i = 0; i < kOamSprites; ++i) s.oam[4 * i + 1] = kSpriteOffscreenY;
    std::copy(room_.cgram[0].begin(), room_.cgram[0].end(), s.cgram.begin());
    write(field, s);
    if (!field.hud.on) {
        s.regs.tm &= kScreenBg12;
        s.regs.ts &= kScreenBg12;
    }
}

FieldCarry carry_from_wram(evermore::span<const std::uint8_t> w) {
    FieldCarry c;
    if (w.size() < 0x20000) return c;
    c.bank7f.assign(w.begin() + kWramBank7F, w.begin() + kWramBank7F + 0x10000);
    for (std::size_t l = 0; l < 2; ++l)
        for (std::size_t k = 0; k < 32; ++k) {
            c.row_buffer[l][k] = read_u16(w, kWramRowBuffer[l] + 2 * k);
            c.col_buffer[l][k] = read_u16(w, kWramColBuffer[l] + 2 * k);
        }
    return c;
}

void carry_to_wram(const FieldCarry& c, evermore::span<std::uint8_t> w) {
    if (w.size() < 0x20000) return;
    if (c.bank7f.size() == 0x10000) std::copy(c.bank7f.begin(), c.bank7f.end(), w.begin() + kWramBank7F);
    for (std::size_t l = 0; l < 2; ++l)
        for (std::size_t k = 0; k < 32; ++k) {
            write_u16(w, kWramRowBuffer[l] + 2 * k, c.row_buffer[l][k]);
            write_u16(w, kWramColBuffer[l] + 2 * k, c.col_buffer[l][k]);
        }
}

void FieldSnes::restore_from_wram(const Field& field, evermore::span<const std::uint8_t> w) {
    if (w.size() < 0x20000) return;
    bank7f_.assign(w.begin() + kWramBank7F, w.begin() + kWramBank7F + 0x10000);
    for (std::size_t l = 0; l < 2; ++l) {
        stream_col[l] = read_u16(w, kWramStreamCol[l]);
        stream_row[l] = read_u16(w, kWramStreamRow[l]);
        for (std::size_t k = 0; k < 32; ++k) {
            row_buffer[l][k] = read_u16(w, kWramRowBuffer[l] + 2 * k);
            col_buffer[l][k] = read_u16(w, kWramColBuffer[l] + 2 * k);
        }
    }
    vram_queue_.clear();
    word_queue_.clear();
    cgram_queue_.clear();
    // Ein Kanal, dessen Bild noch in der VRAM-DMA-Warteschlange des NMI wartet (8-Byte-Einträge ab $013F, Ziel-
    // Wortadresse bei +4, Leseindex $013B, Schreibindex $013D; $808650 schreibt, $8083DD liest), zeigt im VRAM noch
    // das Bild davor.
    std::vector<int> pending;
    for (std::size_t i = read_u16(w, kWramDmaRead) & 0x1F8u; i != (read_u16(w, kWramDmaWrite) & 0x1F8u);
         i = (i + 8) & 0x1F8u)
        pending.push_back(read_u16(w, kWramDmaEntries + 4 + i));
    shown_frame_.assign(field.anim.size(), 0);
    for (std::size_t x = 0; x < field.anim.size(); ++x) {
        const int frame = field.anim[x].frame, n = static_cast<int>(room_.anims[x].frames.size());
        const int word = (kChrByte + slot_chr(room_.anim_first_slot + static_cast<int>(x)) * 32) / 2;
        const bool waiting = std::find(pending.begin(), pending.end(), word) != pending.end();
        load_anim_graphic(field, x, waiting ? (frame + n - 1) % std::max(n, 1) : frame, false);
        if (waiting) load_anim_graphic(field, x, frame, true);
        shown_frame_[x] = static_cast<std::uint8_t>(frame);
    }
    // Ein Zyklus, der in diesem Bild gedreht hat (Zähler = |speed|) und dessen Upload noch wartet, steht in der CGRAM
    // eine Drehung zurück. Nach dem Lader ist der Zähler der angemeldete Anfangswert und nichts wartet.
    cgram = field.palette;
    for (const Field::CycleSlot& s : field.cycles) {
        if (s.speed == 0) continue;
        std::uint8_t a = s.a, b = s.b;
        const bool just = s.counter == (s.speed > 0 ? s.speed : -s.speed);
        if (just && color_upload_pending(w, s)) cycle_unstep(s.speed, a, b);
        apply_cycle(s, a, b, field.palette, cgram);
    }
    for (std::size_t i = 16; i < 128; ++i)
        if (cgram[i] != field.colors[i]) cgram_queue_.emplace_back(static_cast<int>(i), field.colors[i]);
    synced_colors_ = field.colors;
}

}  // namespace evermore

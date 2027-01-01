#include "scene/field_snes.h"

#include <algorithm>
#include <stdexcept>

#include "core/bytes.h"
#include "scene/hud.h"
#include "script/memory.h"

namespace evermore {
namespace {

constexpr int kChrByte = 0x4000;               // BG characters in VRAM
constexpr int kMapWord[2] = {0x0000, 0x0400};  // BG1 and BG2 tilemaps (word addresses, BGnSC $00 and $04)
constexpr int kHudMapByte = 0x1000;            // BG3-Tilemap (BG3SC $08)
constexpr int kHudCharByte = 0x3E90;           // HUD character $3E9 (BG3 character base at word $0000, 2 bpp)
constexpr int kColumns = 17;                   // $0FAE in the field
constexpr int kRows = 15;
// Map view without scripts (write_view): full brightness with blanking off, sprites below the picture (Y $F0),
// only BG1 and BG2 on the screens.
constexpr std::uint8_t kViewInidisp = 0x0F;
constexpr std::size_t kOamSprites = 128;
constexpr std::uint8_t kSpriteOffscreenY = 0xF0;
constexpr std::uint8_t kScreenBg12 = 0x03;
constexpr int kStampBudget = 10;  // $1170, set by the NMI each frame ($808427)

constexpr std::size_t kHudChars = 0x043D44;   // $C4:3D44
constexpr std::size_t kHudColors = 0x043EA4;  // $C4:3EA4
constexpr std::size_t kHudBox = 0x0F8000;     // $CF:8000
constexpr std::uint16_t kHudDigitZero = 0x2BEC, kHudSlash = 0x2BF8, kHudBarRow = 0x2BFF;

// WRAM addresses used for SNES output (offsets in the 128-KB dump).
constexpr std::size_t kWramBank7F = 0x10000;
constexpr std::size_t kLzssRing = 0xA000;      // $7F:A000
constexpr std::size_t kGraphicList = 0xC300;   // $7F:C300
constexpr std::size_t kWindowMirror = 0xC800;  // $7F:C800, BG3 tilemap mirror
constexpr std::size_t kWindowMirrorBytes = 0x800;
constexpr std::size_t kWramStreamCol[2] = {0x0F92, 0x0F9A}, kWramStreamRow[2] = {0x0F8E, 0x0F96};
constexpr std::size_t kWramRowBuffer[2] = {0x097A, 0x09BA}, kWramColBuffer[2] = {0x08FA, 0x093A};
constexpr std::size_t kWramDmaRead = 0x013B, kWramDmaWrite = 0x013D, kWramDmaEntries = 0x013F;

// What the map loader writes to bank $7F (see FieldCarry).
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
    // The grid codec initializes the next free record with all four words pointing back to it (Mesen dumps).
    const std::size_t self = base + 8 * room.stamps.size();
    for (std::size_t j = 0; j < 4; ++j) put(self + 2 * j, static_cast<std::uint16_t>(self));
    // The LZSS decoder's ring at $7FA000 (4 KB) first holds the block 1 graphics list as deltas, with block 3
    // overlaid. $90A0E5 writes the graphics IDs for the channels' frame 0 at the start. $7FC300 holds the
    // cumulative graphics list. Measured on map 97 (WRAM dumps from the title scene). The grid and stamps end
    // below $8000 on all 127 maps (map 101 is largest, through $7FB0), so they never overlap the ring.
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

// PPU scroll format: Screen line 0 shows source line vofs + 1.
std::uint16_t hofs(const Field& f, std::size_t layer) {
    return f.layer_x[layer];
}
std::uint16_t vofs(const Field& f, std::size_t layer) {
    return static_cast<std::uint16_t>(f.layer_y[layer] - 1);
}

// Interpret the 10-bit PPU register as a value near ref. The center picture comes from the register and the
// side strip from the map. If the camera has moved since the frame and the two positions differ, the strips
// still have to join where the center ends.
int near_scroll(int ref, std::uint16_t reg) {
    const int delta = (reg - ref) & 0x3FF;
    return ref + (delta >= 0x200 ? delta - 0x400 : delta);
}

// Is an upload for this color cycle range pending in the NMI CGRAM queue (7-byte entries starting at $1294,
// CGRAM address at +3, read index $1292, write index $1290, writer $8085FA)?
bool color_upload_pending(evermore::span<const std::uint8_t> w, const Field::CycleSlot& s) {
    constexpr std::size_t kEntries = 0x1294, kEntry = 7, kRing = 32 * kEntry;
    std::size_t i = read_u16(w, script::kColorQueueRead) % kRing;
    for (std::size_t n = 0; n < kRing / kEntry && i != read_u16(w, script::kColorQueueWrite);
         ++n, i = (i + kEntry) % kRing)
        if (const int at = w[kEntries + i + 3]; at >= s.first && at < s.first + s.a + s.b) return true;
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
    // The top row has seven slots from column 2, prefilled with the edge. hp ends before slot 3, which holds "/".
    // Each value has three digits of space. The oracle verifies one to three digits. Values are clamped to the box
    // because larger values in the original remain unverified.
    hp = std::clamp(hp, 0, 999);
    max_hp = std::clamp(max_hp, 0, 999);
    const auto h = digits(hp), m = digits(max_hp);
    for (std::size_t i = 0; i < h.size() && i < 3; ++i) box[2 + 3 - h.size() + i] = h[i];
    box[5] = kHudSlash;
    for (std::size_t i = 0; i < m.size() && i < 3; ++i) box[6 + i] = m[i];
    return box;
}

std::array<std::uint16_t, 8> hud_charge_entries(ChargeRow charge) {
    if (charge.is_bar()) {
        const std::uint16_t first = charge.kind == ChargeRow::Kind::BoyBar ? 0x2FE0 : 0x2FE4;
        std::array<std::uint16_t, 8> bar{};
        for (std::size_t i = 0; i < 4; ++i) {
            bar[4 + i] = static_cast<std::uint16_t>(first + i);
            bar[3 - i] = bar[4 + i] | 0x4000;
        }
        return bar;
    }
    constexpr std::uint16_t kEdge = 0x2BE9, kOpen = 0x2BF6, kClose = 0x2BF7;
    std::array<std::uint16_t, 8> row = {kEdge, kOpen, kEdge, kEdge, kEdge, kEdge, kClose, kEdge};
    if (charge.kind == ChargeRow::Kind::Solid) {
        row.fill(kHudBarRow);
        return row;
    }
    int rest = std::clamp(charge.value, 0, 100);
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
        // The loader decompresses block 3 over VRAM $4000, then loads only the slots. Block 3 remains between them
        // and old contents remain before it ($9091E2, title scene frames 507-1636).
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
    shown_frame_.assign(field.anim.size(), 0);  // room.chars holds frame 0 for each channel.
}

// Four 8x8 characters per graphics slot ($909350).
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
    // $8083DD: DMA queue, then object stamp words at $808422. CGRAM goes through $808393.
    for (const auto& [o, v] : vram_queue_) vram[static_cast<std::size_t>(o)] = v;
    for (const auto& [w, v] : word_queue_) write_u16(vram, static_cast<std::size_t>(w) * 2, v);
    for (const auto& [i, v] : cgram_queue_) cgram[static_cast<std::size_t>(i)] = v;
    vram_queue_.clear();
    word_queue_.clear();
    cgram_queue_.clear();
    stamp_budget_ = kStampBudget;
}

void FieldSnes::fill(const Field& field) {
    // $90937E/$9093AF: Clear the tilemap (fill word $808000 = 0), then write 15 rows of 17 entries from the camera
    // cell. The game reads on in bank $7F past the map edge (see FieldCarry).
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
    // The HUD (BG3) belongs to the center. The caller sets up the figures in each strip.
    s.regs.tm = static_cast<std::uint8_t>(s.regs.tm & ~0x04);
    s.regs.ts = static_cast<std::uint8_t>(s.regs.ts & ~0x04);
}

// Both layers are empty in the viewport rows (word 0 or $E800, the high-priority empty stamp).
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
    // Search from the center. Searching from the edge would jump the width by one cell as soon as an empty
    // column enters the viewport (#3981). The center still shows it and the sides stop there.
    const int row0 = view_y >> 4;
    const int centre = std::min((view_x + kSnesWidth / 2) >> 4, room_.width - 1);
    WideRoom room;
    int c = centre;
    while (c >= 0 && !blank_column(c, row0)) --c;
    room.left = std::max(0, view_x - (c + 1) * 16);  // Without an empty column, continue to the map edge.
    c = std::max(0, centre);
    while (c < room_.width && !blank_column(c, row0)) ++c;
    room.right = std::max(0, c * 16 - (view_x + kSnesWidth));
    return room;
}

void FieldSnes::stream(const Field& field) {
    // $9098FF: At most one new row (first) and one new column per layer, through the full WRAM buffers.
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
    // $90A4AB: A cell gets a tilemap word if the layer's tile word changes and the cell is in the last streamed
    // window. The stamp pauses before any cell once the budget goes negative.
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
    // Two 64-byte DMAs: Characters c, c+1 and c+16, c+17 ($90A249).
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

void FieldSnes::write(const Field& field, PpuState& s) const {
    std::copy_n(vram.begin(), 0x1000, s.vram.begin());
    std::copy_n(vram.begin() + kChrByte, 0x8000, s.vram.begin() + kChrByte);
    std::copy(cgram.begin() + 16, cgram.begin() + 128, s.cgram.begin() + 16);
    PpuRegs& r = s.regs;
    r.bgmode = 0x39;  // Mode 1, BG3 priority, BG1 and BG2 with 16x16 tiles
    r.bgsc[0] = 0x00;
    r.bgsc[1] = 0x04;
    r.bg12nba = 0x22;
    for (std::size_t i = 0; i < 2; ++i) {
        r.hofs[i] = hofs(field, i) & 0x3FF;  // The PPU takes 10 bits (values after the write latches, ppu.h).
        r.vofs[i] = vofs(field, i) & 0x3FF;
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
            // 32x32 tilemap and 30 HUD box entries.
            // NOLINTBEGIN(bugprone-misplaced-widening-cast)
            write_u16(s.vram, static_cast<std::size_t>(kHudMapByte + 2 * idx),
                      box[static_cast<std::size_t>(y * 10 + x)]);
            // NOLINTEND(bugprone-misplaced-widening-cast)
        }
    r.bgsc[2] = 0x08;  // BG3 tilemap at word $0800, 32x32
    r.bg34nba = 0x00;  // BG3 characters from word $0000 (HUD characters $3E9-$3FD are below $4000)
    r.hofs[2] = 0;     // Field shadows $0116/$0118: 0 and $FFFF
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
    // A channel whose frame is still in the NMI VRAM DMA queue shows its previous picture in VRAM. Entries are
    // 8 bytes starting at $013F, with destination word address at +4, read index $013B, write index $013D.
    // $808650 writes and $8083DD reads.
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
    // A cycle that rotated this frame (counter = |speed|) and still has a pending upload is one rotation behind
    // in CGRAM. After the loader runs, the counter is at the registered initial value and the queue is empty.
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

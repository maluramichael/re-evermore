#pragma once
// SNES actor output turns draw commands (metasprites at a screen position, SpriteDraw) into an OAM shadow,
// VRAM slot assignments ($C000-$FFFF), and NMI uploads in the same way as the game
// (secret-of-evermore-re docs/oam.md, Europe ROM). Checked against the slice oracle (tests/test_sprite.cpp).
//
// These details preserve byte parity. Output without SNES limits can omit them.
// - Graphics are assigned slots each frame. Each block used (8x8 from $D90000, 16x16 from $EE0000) gets
//   one of 128 or 96 slots from an LRU list. A cache miss triggers an upload.
//   Each frame has a budget of 150 points (8x8 costs 3, 16x16 costs 7). Blocks beyond the budget are omitted.
// - The original's WRAM tables are contiguous ($7E7D51-$7EAE61: block-to-slot maps, slot-to-block maps,
//   list pointers, OAM shadow). The maps are never cleared and large block numbers read and write adjacent tables
//   (8x8 block $1881 overlaps the slot-to-block word for slot 18). The emulated memory retains those bytes.
// - The high OAM table is never reinitialized. Bits after the last entry stay as they were. After full_init,
//   the first entry writes its high bits to byte 0 of the shadow ($D5 = $FFFF).
// - NMI sends uploads and OAM to the PPU only after finalize sets $D9 and while $0F3C is clear.
//   Otherwise the PPU keeps its previous state, even if a slot is already marked as loaded.
#include <array>
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "gfx/ppu.h"
#include "sprite/sprite_rom.h"

namespace evermore {

struct SpriteSlotLists;  // one of the two slot lists (8x8, 16x16), defined in sprite_snes.cpp

// A sprite_compose call ($809032 directly, $80903F from the display list).
struct SpriteDraw {
    std::uint16_t x = 0, y = 0;    // DP $02/$04: anchor in signed 16-bit screen pixels
    std::uint8_t attr = 0;         // DP $06: added to chunk flags (priority, palette)
    std::uint8_t mask = 0xCE;      // DP $07: chunk flag mask ($809032 sets $CE, display list uses the node)
    std::uint32_t metasprite = 0;  // 24-bit ROM pointer
};

class SpriteSnes {
public:
    explicit SpriteSnes(evermore::span<const std::uint8_t> rom);

    void full_init();                   // $808E99: clear tables, shadow, and PPU OAM, reset lists
    void begin_frame();                 // $808F84: age slots, clear queues only after finalize
    void compose(const SpriteDraw& d);  // $809032/$80903F
    void finalize();                    // $808FED: clear the rest of the shadow, close upload queues
    void nmi();                         // $808268-$80830B: uploads and OAM after finalize
    bool nmi_ready() const { return d9_ != 0; }
    // Reserve and release slots for other graphics ($808DB4, $808E51), with a VRAM word range as in DP $2E/$30.
    void reserve(std::uint16_t first_word, std::uint16_t last_word);
    void unreserve();
    // Write bytes to the OAM shadow at offset at (flight radar, $80D856). Bytes past the end have no effect.
    void write_shadow(std::size_t at, evermore::span<const std::uint8_t> bytes);
    // Map tile animation ($90A288) shares transfer time with actors. Each BG tile image it uploads this frame costs
    // 12 points of the upload budget. tiles_left counts remaining uploads (10 - uploads).
    void share_budget_with_tiles(std::uint16_t tiles_left);
    int load_budget() const { return d8_; }
    std::uint16_t oam_offset() const { return d3_; }

    // Resume mid-game from a WRAM dump (128 KB, $7E0000 at 0): tables, queues, and buffers.
    // The dump excludes VRAM and PPU OAM.
    void restore_from_wram(evermore::span<const std::uint8_t> wram);

    // Copy OAM and sprite tiles ($C000-$FFFF) to the frame state.
    void write(PpuState& s) const;

    // PPU state: OAM and VRAM as the last NMI left them. Other parts of the game write directly to reserved
    // slots through vram.
    std::array<std::uint8_t, 544> oam{};
    std::vector<std::uint8_t> vram = std::vector<std::uint8_t>(0x10000);

    // OAM shadow $7EAC42 and slot assignments for verification.
    evermore::span<const std::uint8_t> shadow() const;
    // WRAM accesses outside the emulated range (large block numbers and overflows) and reads outside the ROM.
    // Should stay at 0.
    int stray_accesses() const { return stray_ + rom_.misses(); }

private:
    std::uint8_t mem(std::uint32_t addr);
    std::uint16_t mem16(std::uint32_t addr);
    void set(std::uint32_t addr, std::uint8_t v);
    void set16(std::uint32_t addr, std::uint16_t v);
    void init_lists(const SpriteSlotLists& l);
    void age(const SpriteSlotLists& l);
    void unlink(const SpriteSlotLists& l, std::uint8_t s);
    void push_used(const SpriteSlotLists& l, std::uint8_t s);
    int allocate(const SpriteSlotLists& l, std::uint16_t block);
    void load(const SpriteSlotLists& l, std::uint8_t s, std::uint16_t block);
    void reset_body();
    void compose_chunks(const SpriteDraw& d, int count, bool fast);
    void emit_slow(const SpriteDraw& d, std::uint8_t flags, std::uint8_t off);
    void emit_fast(const SpriteDraw& d, std::uint8_t flags, std::uint8_t off);
    bool advance_high();
    void put_entry(std::uint8_t x, std::uint8_t y, std::uint8_t tile, std::uint8_t attr);
    void reserve_range(const SpriteSlotLists& l, std::uint8_t first, std::uint8_t end, bool check_first);

    SpriteRom rom_;
    LargeSlotTables large_;
    std::vector<std::uint8_t> mem_;  // WRAM $7E7D51-$7EAE61
    // Direct page and counters: queue lengths in bytes ($CB, $CD), buffer positions ($CF, $D1), OAM byte ($D3),
    // high-table byte and bit ($D5, $D7), upload budget ($D8), finalize flag ($D9), and fill level ($143A).
    std::uint16_t cb_ = 0, cd_ = 0, cf_ = 0, d1_ = 0, d3_ = 0, d5_ = 0xFFFF, high_water_ = 0;
    std::uint8_t d7_ = 0x40, d8_ = 0x96, d9_ = 0;
    std::array<std::uint16_t, 51> small_queue_{};                                // $7E15D8: VRAM word addresses
    std::array<std::uint16_t, 22> large_queue_{};                                // $7E163E
    std::vector<std::uint8_t> small_buffer_ = std::vector<std::uint8_t>(0x640);  // $7E6C91
    std::vector<std::uint8_t> large_buffer_ = std::vector<std::uint8_t>(0xA80);  // $7E72D1
    int stray_ = 0;
};

}  // namespace evermore

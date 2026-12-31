#include "sprite/sprite_snes.h"

#include <algorithm>

#include "core/bytes.h"

namespace evermore {

// One of two slot lists: block-to-slot map (byte), slot-to-block map (word), and doubly linked next/prev lists.
// The free sentinel tracks free slots, oldest first. The used sentinel tracks slots used in this frame.
struct SpriteSlotLists {
    std::uint32_t map, slot_block, next, prev;
    std::uint8_t slots, free, used, cost;
};

namespace {

// WRAM range $7E7D51-$7EAE61, with addresses as bank offsets.
constexpr std::uint32_t kMemBase = 0x7D51, kMemEnd = 0xAE62;
constexpr std::uint32_t kShadow = 0xAC42;  // OAM shadow, 512 + 32 bytes
constexpr std::size_t kOamSize = 544;
constexpr std::uint8_t kEmptyOam = 0xE0;          // fill byte at $808DB2
constexpr std::uint8_t kEmptyBlock = 0xFF;        // fill byte at $808DB1
constexpr std::uint8_t kBudget = 0x96;            // $808FE5
constexpr std::uint16_t kSmallVramWord = 0x6000;  // $80A4E8: word $6000 + 16 * slot
constexpr std::uint16_t kOamFull = 0xFE00;        // $80910D: stop at 128 entries ($D3 >= $200)

constexpr SpriteSlotLists kSmall{0x7D51, 0x95AE, 0x96AE, 0x9730, 0x80, 0x80, 0x81, 3};  // $80A4B4
constexpr SpriteSlotLists kLarge{0x97B2, 0xAABC, 0xAB7C, 0xABDE, 0x60, 0x60, 0x61, 7};  // $8096FD

// WRAM for restore_from_wram.
constexpr std::size_t kWramSize = 0x20000;
constexpr std::size_t kWramCb = 0xCB, kWramCd = 0xCD, kWramCf = 0xCF, kWramD1 = 0xD1, kWramD3 = 0xD3;
constexpr std::size_t kWramD5 = 0xD5, kWramD7 = 0xD7, kWramD8 = 0xD8, kWramD9 = 0xD9, kWramHighWater = 0x143A;
constexpr std::size_t kWramSmallQueue = 0x15D8, kWramLargeQueue = 0x163E;
constexpr std::size_t kWramSmallBuffer = 0x6C91, kWramLargeBuffer = 0x72D1;

std::uint16_t sign_extend(std::uint8_t v) {
    return static_cast<std::uint16_t>(static_cast<std::int8_t>(v));
}
std::uint16_t add16(std::uint16_t a, std::uint16_t b) {
    return static_cast<std::uint16_t>(a + b);
}

}  // namespace

SpriteSnes::SpriteSnes(evermore::span<const std::uint8_t> rom)
    : rom_(rom), large_(read_large_slot_tables(rom)), mem_(kMemEnd - kMemBase, 0) {}

// --- Emulated WRAM ----------------------------------------------------------------------------------------------

std::uint8_t SpriteSnes::mem(std::uint32_t addr) {
    if (addr < kMemBase || addr >= kMemEnd) {
        ++stray_;
        return 0;
    }
    return mem_[addr - kMemBase];
}
std::uint16_t SpriteSnes::mem16(std::uint32_t addr) {
    return static_cast<std::uint16_t>(mem(addr) | mem(addr + 1) << 8);
}
void SpriteSnes::set(std::uint32_t addr, std::uint8_t v) {
    if (addr < kMemBase || addr >= kMemEnd) {
        ++stray_;
        return;
    }
    mem_[addr - kMemBase] = v;
}
void SpriteSnes::set16(std::uint32_t addr, std::uint16_t v) {
    set(addr, static_cast<std::uint8_t>(v));
    set(addr + 1, static_cast<std::uint8_t>(v >> 8));
}

evermore::span<const std::uint8_t> SpriteSnes::shadow() const {
    return evermore::span<const std::uint8_t>(mem_).subspan(kShadow - kMemBase, kOamSize);
}
void SpriteSnes::write_shadow(std::size_t at, evermore::span<const std::uint8_t> bytes) {
    for (std::size_t i = 0; i < bytes.size() && at + i < kOamSize; ++i)
        set(static_cast<std::uint32_t>(kShadow + at + i), bytes[i]);
}

// --- Lists ------------------------------------------------------------------------------------------------------

// $808F42: all slots free in ascending order, used list empty.
void SpriteSnes::init_lists(const SpriteSlotLists& l) {
    std::uint8_t x = l.free;
    for (std::uint8_t y = 0; y != l.used; ++y) {
        set(l.prev + y, x);
        set(l.next + x, y);
        x = y;
    }
    for (std::uint8_t y = l.used; y != l.used + 1; ++y) {
        set(l.prev + y, y);
        set(l.next + y, y);
    }
}

// $808F9B: append the slots used this frame to the free list, most recently used first.
void SpriteSnes::age(const SpriteSlotLists& l) {
    const std::uint8_t head = mem(l.next + l.used);
    if (head != l.used) {
        const std::uint8_t tail = mem(l.prev + l.free);
        set(l.next + tail, head);
        set(l.prev + head, tail);
        const std::uint8_t last = mem(l.prev + l.used);
        set(l.next + last, l.free);
        set(l.prev + l.free, last);
    }
    set(l.next + l.used, l.used);
    set(l.prev + l.used, l.used);
}

void SpriteSnes::unlink(const SpriteSlotLists& l, std::uint8_t s) {
    const std::uint8_t next = mem(l.next + s);
    const std::uint8_t prev = mem(l.prev + s);
    set(l.prev + next, prev);
    set(l.next + prev, next);
}

void SpriteSnes::push_used(const SpriteSlotLists& l, std::uint8_t s) {
    const std::uint8_t head = mem(l.next + l.used);
    set(l.prev + head, s);
    set(l.next + l.used, s);
    set(l.next + s, head);
    set(l.prev + s, l.used);
}

// Slot for a block ($809157 onward / $809236 onward): use the mapped slot on a hit, otherwise the oldest free
// slot if the budget allows. -1 means no slot, so the chunk is missing from this frame.
int SpriteSnes::allocate(const SpriteSlotLists& l, std::uint16_t block) {
    const std::uint8_t s = mem(l.map + block);
    if (mem16(l.slot_block + 2u * s) == block) {
        unlink(l, s);
        push_used(l, s);
        return s;
    }
    if (d8_ < l.cost) return -1;
    const std::uint8_t head = mem(l.next + l.free);
    if (head == l.free) return -1;
    d8_ = static_cast<std::uint8_t>(d8_ - l.cost);
    load(l, head, block);
    return head;
}

// Loaders $80A4B4 / $8096FD: move slot s (head of the free list) to used, update both maps, write the graphics to
// the buffer, and queue the VRAM address. The previous block's old map entry stays in place.
void SpriteSnes::load(const SpriteSlotLists& l, std::uint8_t s, std::uint16_t block) {
    const std::uint8_t next = mem(l.next + s);
    set(l.next + l.free, next);
    set(l.prev + next, l.free);
    push_used(l, s);
    set(l.map + block, s);
    set16(l.slot_block + 2u * s, block);
    if (&l == &kSmall) {
        const std::size_t q = cb_ / 2u;
        if (q < small_queue_.size()) small_queue_[q] = static_cast<std::uint16_t>(kSmallVramWord + 16 * s);
        cb_ = add16(cb_, 2);
        const SmallBlock g = rom_.small_block(block);
        if (cf_ + g.size() <= small_buffer_.size()) std::copy(g.begin(), g.end(), small_buffer_.begin() + cf_);
        cf_ = add16(cf_, static_cast<std::uint16_t>(g.size()));
    } else {
        const std::size_t q = cd_ / 2u;
        if (q < large_queue_.size()) large_queue_[q] = large_.vram_word[s];
        cd_ = add16(cd_, 2);
        const LargeBlock g = rom_.large_block(block);
        if (d1_ + g.size() <= large_buffer_.size()) std::copy(g.begin(), g.end(), large_buffer_.begin() + d1_);
        d1_ = add16(d1_, static_cast<std::uint16_t>(g.size()));
    }
}

// --- Frame processing -------------------------------------------------------------------------------------------

void SpriteSnes::full_init() {
    std::fill_n(mem_.begin() + (kSmall.slot_block - kMemBase), 0x100, kEmptyBlock);
    std::fill_n(mem_.begin() + (kLarge.slot_block - kMemBase), 0xC0, kEmptyBlock);
    std::fill_n(mem_.begin() + (kShadow - kMemBase), kOamSize, kEmptyOam);
    high_water_ = 0;
    oam.fill(kEmptyOam);
    d9_ = 0;
    d3_ = 0;
    d5_ = 0xFFFF;
    d7_ = 0x40;
    init_lists(kSmall);
    init_lists(kLarge);
    reset_body();
}

void SpriteSnes::begin_frame() {
    if (d9_ == 0) return;
    d9_ = 0;
    reset_body();
}

// $808F8B
void SpriteSnes::reset_body() {
    cb_ = cd_ = cf_ = d1_ = 0;
    age(kSmall);
    age(kLarge);
    d8_ = kBudget;
}

void SpriteSnes::finalize() {
    // Clear entries from [$143A] down to $D3. Both are multiples of 4. A gap that is not a multiple of 4 (broken WRAM
    // dump) would loop forever in the original. Here it stops below $D3 and counts as an invalid access.
    if (d3_ < high_water_) {
        if ((high_water_ - d3_) % 4 != 0) ++stray_;
        for (int x = high_water_ - 4; x >= d3_; x -= 4)
            for (int i = 0; i < 4; ++i) set(kShadow + static_cast<std::uint32_t>(x + i), kEmptyOam);
    }
    high_water_ = d3_;
    // End of the queues. The index here is an 8-bit register ($809013).
    if (const std::size_t i = (cb_ & 0xFFu) / 2u; i < small_queue_.size()) small_queue_[i] = 0;
    if (const std::size_t i = (cd_ & 0xFFu) / 2u; i < large_queue_.size()) large_queue_[i] = 0;
    d3_ = 0;
    d5_ = 0x01FF;
    d7_ = 0x40;
    d9_ = 1;
}

// $808268-$808309: 8x8 tiles (32 bytes per entry), 16x16 (64 bytes at the address, 64 at address | $100), then
// the OAM shadow. The source continues across entries like the original DMA address.
void SpriteSnes::nmi() {
    if (d9_ == 0) return;
    auto put = [&](std::uint16_t word, const std::uint8_t* src, std::size_t n) {
        for (std::size_t i = 0; i < n; ++i) vram[((word & 0x7FFF) * 2u + i) & 0xFFFF] = src[i];
    };
    std::size_t src = 0;
    for (std::size_t i = 0; i < small_queue_.size() && small_queue_[i] != 0; ++i, src += 32)
        if (src + 32 <= small_buffer_.size()) put(small_queue_[i], &small_buffer_[src], 32);
    src = 0;
    for (std::size_t i = 0; i < large_queue_.size() && large_queue_[i] != 0; ++i, src += 128) {
        if (src + 128 > large_buffer_.size()) break;
        put(large_queue_[i], &large_buffer_[src], 64);
        put(static_cast<std::uint16_t>(large_queue_[i] | 0x100), &large_buffer_[src + 64], 64);
    }
    std::copy(mem_.begin() + (kShadow - kMemBase), mem_.begin() + (kShadow - kMemBase) + kOamSize, oam.begin());
}

// --- sprite_compose ----------------------------------------------------------------------------------------------

// $809049 onward: with three or more chunks, header bounds (left, top, width, height) classify the metasprite as
// offscreen (skip it), fully visible (fast path with 8-bit additions and no per-chunk check), or clipped.
void SpriteSnes::compose(const SpriteDraw& d) {
    const int count = rom_.byte(d.metasprite);
    if (count == 0) return;
    if (count < 3) return compose_chunks(d, count, false);
    auto hdr = [&](std::uint32_t i) { return rom_.byte(d.metasprite + i); };
    const std::uint16_t left = add16(sign_extend(hdr(2)), d.x);
    bool fast_x = false;
    if (left < 0x100) {
        fast_x = left + hdr(4) < 0x100;
    } else if (!negative16(left - 0x100) || negative16(left + hdr(4))) {
        return;
    }
    const std::uint16_t top = add16(sign_extend(hdr(3)), d.y);
    const bool top_in = top < 0xE0;
    if (!top_in && (!negative16(top - 0xE0) || negative16(top + hdr(5)))) return;
    compose_chunks(d, count, fast_x && top_in && top + hdr(5) < 0xE0);
}

// Read each chunk from dataoff ($8090F7 / $8092EC). The chunk pointer is an 8-bit index.
void SpriteSnes::compose_chunks(const SpriteDraw& d, int count, bool fast) {
    std::uint8_t off = rom_.byte(d.metasprite + 1);
    for (int left = count; left > 0; --left, off = static_cast<std::uint8_t>(off + 5)) {
        if (d3_ & kOamFull) return;
        const std::uint8_t flags = rom_.byte(d.metasprite + off);
        if (fast)
            emit_fast(d, flags, off);
        else
            emit_slow(d, flags, off);
    }
}

// $8091D6 / $8092BF: advance the high-table bit. True at the start of a new byte, which is overwritten.
// Later entries in the same byte are ORed into it.
bool SpriteSnes::advance_high() {
    if ((d7_ << 1) & 0x80) {
        d5_ = add16(d5_, 1);
        d7_ = 1;
        return true;
    }
    d7_ = static_cast<std::uint8_t>(d7_ << 2);
    return false;
}

void SpriteSnes::put_entry(std::uint8_t x, std::uint8_t y, std::uint8_t tile, std::uint8_t attr) {
    set(kShadow + d3_, x);
    set(kShadow + d3_ + 1u, y);
    set(kShadow + d3_ + 2u, tile);
    set(kShadow + d3_ + 3u, attr);
    d3_ = add16(d3_, 4);
}

// Slow path ($80911D / $8091FC): 16-bit positions. Skip a chunk if it is entirely offscreen.
void SpriteSnes::emit_slow(const SpriteDraw& d, std::uint8_t flags, std::uint8_t off) {
    const bool large = flags & 1;
    const std::uint32_t xo = static_cast<std::uint8_t>(off + 1);
    const std::uint16_t x = add16(sign_extend(rom_.byte(d.metasprite + xo)), d.x);
    const int edge = large ? 0xFFF1 : 0xFFF9;  // -15 or -7
    if (negative16(x - edge) || !negative16(x - 0x100)) return;
    const std::uint16_t y = add16(sign_extend(rom_.byte(d.metasprite + xo + 1)), d.y);
    if (negative16(y - edge) || !negative16(y - 0xE0)) return;
    const std::uint16_t block = rom_.word(d.metasprite + xo + 2);
    const int slot = allocate(large ? kLarge : kSmall, block);
    if (slot < 0) return;
    const auto attr = static_cast<std::uint8_t>((flags & d.mask) + d.attr);
    const std::uint8_t xhi = static_cast<std::uint8_t>(x >> 8);
    if (!large) {
        put_entry(static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y), static_cast<std::uint8_t>(slot), attr);
        if (advance_high())
            set(kShadow + d5_, xhi & 1);
        else if (x & 0x8000)
            set(kShadow + d5_, mem(kShadow + d5_) | d7_);
        return;
    }
    put_entry(static_cast<std::uint8_t>(x), static_cast<std::uint8_t>(y), large_.tile[slot],
              attr | large_.name_table[slot]);
    if (advance_high()) {
        set(kShadow + d5_, (xhi & 1) | 2);
    } else {
        std::uint8_t bits = static_cast<std::uint8_t>(d7_ << 1);
        if (x & 0x8000) bits |= d7_;
        set(kShadow + d5_, mem(kShadow + d5_) | bits);
    }
}

// Fast path ($809316 / $8093C0): the whole metasprite is on screen, positions are 8-bit sums, and X bit 8 stays 0.
void SpriteSnes::emit_fast(const SpriteDraw& d, std::uint8_t flags, std::uint8_t off) {
    const bool large = flags & 1;
    const auto xo = static_cast<std::uint8_t>(off + 1);
    const auto yo = static_cast<std::uint8_t>(off + 2);
    const auto x = static_cast<std::uint8_t>(rom_.byte(d.metasprite + xo) + d.x);
    const auto y = static_cast<std::uint8_t>(rom_.byte(d.metasprite + yo) + d.y);
    const std::uint16_t block = rom_.word(d.metasprite + yo + 1u);
    const int slot = allocate(large ? kLarge : kSmall, block);
    if (slot < 0) return;
    const auto attr = static_cast<std::uint8_t>((flags & d.mask) + d.attr);
    if (!large) {
        put_entry(x, y, static_cast<std::uint8_t>(slot), attr);
        if (advance_high()) set(kShadow + d5_, 0);
        return;
    }
    put_entry(x, y, large_.tile[slot], attr | large_.name_table[slot]);
    if (advance_high())
        set(kShadow + d5_, 2);
    else
        set(kShadow + d5_, mem(kShadow + d5_) | static_cast<std::uint8_t>(d7_ << 1));
}

// $90A288: 16-bit arithmetic on $D8/$D9 (the high byte is the finalize flag), clamped to 0.
void SpriteSnes::share_budget_with_tiles(std::uint16_t tiles_left) {
    const auto uploads = static_cast<std::uint16_t>(10 - tiles_left);
    auto word = static_cast<std::uint16_t>((d8_ | d9_ << 8) - static_cast<std::uint16_t>(uploads * 12));
    if (word & 0x8000) word = 0;
    d8_ = static_cast<std::uint8_t>(word);
    d9_ = static_cast<std::uint8_t>(word >> 8);
}

// --- Sprite slots for other graphics ----------------------------------------------------------------------------

// $808DB4: remove slots [first, end) from the lists and link each to itself. The original has a bug in 8-bit mode:
// it writes byte $FF at slot-to-block + s instead of + 2s, affecting the word for slot s/2.
void SpriteSnes::reserve_range(const SpriteSlotLists& l, std::uint8_t first, std::uint8_t end, bool check_first) {
    std::uint8_t s = first;
    if (check_first && s == end) return;
    do {
        const std::uint8_t next = mem(l.next + s);
        const std::uint8_t prev = mem(l.prev + s);
        set(l.prev + next, prev);
        set(l.next + prev, next);
        set(l.next + s, s);
        set(l.prev + s, s);
        set(l.slot_block + s, kEmptyBlock);
        ++s;
    } while (s != end);
}

void SpriteSnes::reserve(std::uint16_t first_word, std::uint16_t last_word) {
    const int t0 = (first_word & 0x1FF0) >> 4;
    const int t1 = ((last_word & 0x1FF0) >> 4) + 1;
    if (t0 < 0x80)
        reserve_range(kSmall, static_cast<std::uint8_t>(t0), static_cast<std::uint8_t>(std::min(t1, 0x80)), false);
    if (t1 < 0x80) return;
    const int first = ((std::max(t0 - 0x80, 0)) >> 2) & ~7;
    const int end = ((t1 - 0x80) >> 2) | 7;
    reserve_range(kLarge, static_cast<std::uint8_t>(first), static_cast<std::uint8_t>(end), true);
}

// $808E51: prepend the self-linked slots to the free list, highest to lowest.
void SpriteSnes::unreserve() {
    for (const SpriteSlotLists* l : {&kSmall, &kLarge}) {
        for (int s = l->slots - 1; s >= 0; --s) {
            if (mem(l->next + static_cast<std::uint32_t>(s)) != s) continue;
            const std::uint8_t head = mem(l->next + l->free);
            set(l->next + static_cast<std::uint32_t>(s), head);
            set(l->prev + head, static_cast<std::uint8_t>(s));
            set(l->prev + static_cast<std::uint32_t>(s), l->free);
            set(l->next + l->free, static_cast<std::uint8_t>(s));
        }
    }
}

// --- Input and output -------------------------------------------------------------------------------------------

void SpriteSnes::restore_from_wram(evermore::span<const std::uint8_t> wram) {
    require_bytes(wram, 0, kWramSize);
    std::copy(wram.begin() + kMemBase, wram.begin() + kMemEnd, mem_.begin());
    cb_ = read_u16(wram, kWramCb);
    cd_ = read_u16(wram, kWramCd);
    cf_ = read_u16(wram, kWramCf);
    d1_ = read_u16(wram, kWramD1);
    d3_ = read_u16(wram, kWramD3);
    d5_ = read_u16(wram, kWramD5);
    d7_ = wram[kWramD7];
    d8_ = wram[kWramD8];
    d9_ = wram[kWramD9];
    high_water_ = read_u16(wram, kWramHighWater);
    for (std::size_t i = 0; i < small_queue_.size(); ++i) small_queue_[i] = read_u16(wram, kWramSmallQueue + 2 * i);
    for (std::size_t i = 0; i < large_queue_.size(); ++i) large_queue_[i] = read_u16(wram, kWramLargeQueue + 2 * i);
    std::copy_n(wram.begin() + kWramSmallBuffer, small_buffer_.size(), small_buffer_.begin());
    std::copy_n(wram.begin() + kWramLargeBuffer, large_buffer_.size(), large_buffer_.begin());
}

void SpriteSnes::write(PpuState& s) const {
    s.oam = oam;
    std::copy(vram.begin() + 0xC000, vram.end(), s.vram.begin() + 0xC000);
}

}  // namespace evermore

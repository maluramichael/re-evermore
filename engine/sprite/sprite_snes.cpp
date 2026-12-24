#include "sprite/sprite_snes.h"

#include <algorithm>

#include "core/bytes.h"

namespace evermore {

// Eine der beiden Platzlisten: Karte Block -> Platz (Byte), Platz -> Block (Wort), doppelt verkettete Listen
// next/prev mit den Wächtern free (freie Plätze, älteste zuerst) und used (in diesem Bild benutzt).
struct SpriteSlotLists {
    std::uint32_t map, slot_block, next, prev;
    std::uint8_t slots, free, used, cost;
};

namespace {

// WRAM-Bereich $7E7D51-$7EAE61, Adressen als Bankversatz.
constexpr std::uint32_t kMemBase = 0x7D51, kMemEnd = 0xAE62;
constexpr std::uint32_t kShadow = 0xAC42;  // OAM-Schatten, 512 + 32 Byte
constexpr std::size_t kOamSize = 544;
constexpr std::uint8_t kEmptyOam = 0xE0;          // Füllbyte $808DB2
constexpr std::uint8_t kEmptyBlock = 0xFF;        // Füllbyte $808DB1
constexpr std::uint8_t kBudget = 0x96;            // $808FE5
constexpr std::uint16_t kSmallVramWord = 0x6000;  // $80A4E8: Wort $6000 + 16 * Platz
constexpr std::uint16_t kOamFull = 0xFE00;        // $80910D: ab 128 Einträgen ($D3 >= $200) Schluss

constexpr SpriteSlotLists kSmall{0x7D51, 0x95AE, 0x96AE, 0x9730, 0x80, 0x80, 0x81, 3};  // $80A4B4
constexpr SpriteSlotLists kLarge{0x97B2, 0xAABC, 0xAB7C, 0xABDE, 0x60, 0x60, 0x61, 7};  // $8096FD

// WRAM für restore_from_wram.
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

// --- nachgebildeter WRAM-Bereich --------------------------------------------------------------------------------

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
std::uint16_t SpriteSnes::small_slot_block(int slot) const {
    return read_u16(mem_, kSmall.slot_block - kMemBase + 2 * static_cast<std::size_t>(slot));
}
std::uint16_t SpriteSnes::large_slot_block(int slot) const {
    return read_u16(mem_, kLarge.slot_block - kMemBase + 2 * static_cast<std::size_t>(slot));
}

// --- Listen ------------------------------------------------------------------------------------------------------

// $808F42: alle Plätze frei in aufsteigender Reihenfolge, used leer.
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

// $808F9B: die in diesem Bild benutzten Plätze (zuletzt benutzter zuerst) hinten an die freie Liste.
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

// Platz für einen Block ($809157 ff. / $809236 ff.): Treffer über die Karte, sonst der älteste freie Platz, wenn
// das Budget reicht. -1: kein Platz, das Stück fehlt in diesem Bild.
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

// Lader $80A4B4 / $8096FD: Platz s (Kopf der freien Liste) nach used, Karte und Platz-zu-Block setzen, Grafik in
// den Puffer und die VRAM-Adresse in die Warteschlange. Der alte Karteneintrag des vorigen Blocks bleibt stehen.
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

// --- Bildablauf --------------------------------------------------------------------------------------------------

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
    // Einträge von [$143A] abwärts bis $D3 leeren. Beide sind Vielfache von 4; ein Abstand, der es nicht ist
    // (kaputter WRAM-Abzug), ließe das Original endlos laufen: hier endet es unter $D3 und zählt als Fehlzugriff.
    if (d3_ < high_water_) {
        if ((high_water_ - d3_) % 4 != 0) ++stray_;
        for (int x = high_water_ - 4; x >= d3_; x -= 4)
            for (int i = 0; i < 4; ++i) set(kShadow + static_cast<std::uint32_t>(x + i), kEmptyOam);
    }
    high_water_ = d3_;
    // Ende der Warteschlangen; der Index ist hier ein 8-Bit-Register ($809013).
    {
        const std::size_t i = (cb_ & 0xFFu) / 2u;
        if (i < small_queue_.size()) small_queue_[i] = 0;
    }
    {
        const std::size_t i = (cd_ & 0xFFu) / 2u;
        if (i < large_queue_.size()) large_queue_[i] = 0;
    }
    d3_ = 0;
    d5_ = 0x01FF;
    d7_ = 0x40;
    d9_ = 1;
}

// $808268-$808309: 8x8-Kacheln (32 Byte je Eintrag), 16x16 (64 Byte an die Adresse, 64 an Adresse | $100), dann
// der OAM-Schatten. Die Quelle läuft über die Einträge hinweg weiter, wie die DMA-Adresse im Original.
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

// $809049 ff.: ab drei Stücken prüft ein Rahmen im Kopf (links, oben, Breite, Höhe), ob das Metasprite ganz
// außerhalb liegt (nichts), ganz im Bild (schneller Weg ohne Einzelprüfung, 8-Bit-Additionen) oder am Rand.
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

// Stück für Stück ab dataoff ($8090F7 / $8092EC); der Stückzeiger ist ein 8-Bit-Index.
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

// $8091D6 / $8092BF: Bit der hohen Tabelle weiterrücken; true, wenn ein neues Byte beginnt (es wird dann
// überschrieben, spätere Einträge desselben Bytes ODERn hinein).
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

// Langsamer Weg ($80911D / $8091FC): Position 16 Bit, Stück weg, wenn es ganz außerhalb liegt.
void SpriteSnes::emit_slow(const SpriteDraw& d, std::uint8_t flags, std::uint8_t off) {
    const bool large = flags & 1;
    const std::uint32_t xo = static_cast<std::uint8_t>(off + 1);
    const std::uint16_t x = add16(sign_extend(rom_.byte(d.metasprite + xo)), d.x);
    const int edge = large ? 0xFFF1 : 0xFFF9;  // -15 bzw. -7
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

// Schneller Weg ($809316 / $8093C0): ganzes Metasprite im Bild, Positionen als 8-Bit-Summen, X-Bit 8 bleibt 0.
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

// $90A288: 16-Bit-Rechnung auf $D8/$D9 (das High-Byte ist der finalize-Merker), unter 0 wird 0.
void SpriteSnes::share_budget_with_tiles(std::uint16_t tiles_left) {
    const auto uploads = static_cast<std::uint16_t>(10 - tiles_left);
    auto word = static_cast<std::uint16_t>((d8_ | d9_ << 8) - static_cast<std::uint16_t>(uploads * 12));
    if (word & 0x8000) word = 0;
    d8_ = static_cast<std::uint8_t>(word);
    d9_ = static_cast<std::uint8_t>(word >> 8);
}

// --- fremde Grafik in den Sprite-Plätzen -------------------------------------------------------------------------

// $808DB4: Plätze [first, end) aus den Listen nehmen und auf sich selbst verketten. Fehler des Originals: im
// 8-Bit-Modus schreibt es $FF als Byte nach Platz-zu-Block + s statt + 2s (trifft das Wort von Platz s/2).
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

// $808E51: selbstverkettete Plätze von oben nach unten vorn in die freie Liste.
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

// --- Ein- und Ausgabe --------------------------------------------------------------------------------------------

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

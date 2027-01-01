#include "script/vm.h"

#include "text/dialogue.h"
#include "text/language.h"

#include "core/format.h"

#include "core/bytes.h"
#include "script/main_loop.h"

namespace evermore::script {

namespace {
constexpr std::uint32_t kScripts = 0x938000;     // $93:8000, start of the script table (Europe)
constexpr std::uint32_t kMapScripts = 0x93801B;  // $93:801B, 5 bytes per map, first 3 are the start pointer

}  // namespace

Vm::Vm(Bytes rom) : mem(0x20000, 0), rom_(rom) {
    install_control_ops();
    install_variable_ops();
    install_call_ops();
}

std::uint16_t Vm::r16(std::uint32_t a) const {
    return u16(mem[a] | mem[a + 1] << 8);
}
std::uint32_t Vm::r32(std::uint32_t a) const {
    return r16(a) | static_cast<std::uint32_t>(r16(a + 2)) << 16;
}
void Vm::w16(std::uint32_t a, std::uint16_t v) {
    mem[a] = static_cast<std::uint8_t>(v);
    mem[a + 1] = static_cast<std::uint8_t>(v >> 8);
}
void Vm::w32(std::uint32_t a, std::uint32_t v) {
    w16(a, u16(v));
    w16(a + 2, u16(v >> 16));
}

std::uint8_t Vm::rom8(std::uint32_t snes) const {
    const std::size_t off = hirom_to_file(snes);
    return off < rom_.size() ? rom_[off] : 0;  // out of range: 0; no exception is thrown during a tick
}

std::uint16_t Vm::rom16(std::uint32_t snes) const {
    const std::size_t off = hirom_to_file(snes);
    return off + 1 < rom_.size() ? peek_u16(rom_, off) : 0;
}

std::uint32_t Vm::unpack(std::uint32_t packed) {
    const std::uint32_t bank = (0x93 + (packed >> 15)) & 0xFF;
    return bank << 16 | (packed & 0x7FFF) | 0x8000;
}

void Vm::fail(const std::string& what) {
    if (error.empty()) error = evermore::format("{} bei ${:06X}, Slot ${:04X}", what, pc_, slot_);
}

std::uint8_t Vm::fetch8() {
    const std::uint8_t b = rom8(pc_);
    pc_ = (pc_ & 0xFF0000) | ((pc_ + 1) & 0xFFFF);  // INC $82 does not carry into the bank
    return b;
}
std::uint16_t Vm::fetch16() {
    const std::uint16_t lo = fetch8();
    return u16(lo | fetch8() << 8);
}
int Vm::fetch_text() {
    const std::uint32_t at = pc_;
    const int id = fetch16() / 3;
    text_at_[id] = at;
    return id;
}
std::vector<std::uint8_t> Vm::text(int id) const {
    const auto at = text_at_.find(id);
    if (text_language() && at != text_at_.end()) {
        auto bytes = language_text(*text_language(), rom_, at->second);
        if (!bytes.empty()) return bytes;
    }
    return text_raw(rom_, id);
}
std::uint32_t Vm::fetch24() {
    const std::uint32_t lo = fetch16();
    return lo | static_cast<std::uint32_t>(fetch8()) << 16;
}

std::uint16_t random_step(evermore::span<std::uint8_t> mem, bool& carry) {
    const auto r = [&](unsigned at) { return read_u16(mem, kRng + at); };
    const auto step = [&](unsigned src, unsigned inc, unsigned add) {
        std::uint32_t a = r(src);
        const bool out = a & 0x8000;
        a = ((a << 1) | (carry ? 1u : 0u)) & 0xFFFF;
        if (out) write_u16(mem, kRng + inc, u16(r(inc) + 1));
        a += r(add) + (out ? 1u : 0u);
        carry = a > 0xFFFF;
        write_u16(mem, kRng + src, u16(a));
        return u16(a);
    };
    step(6, 4, 2);
    step(4, 2, 0);
    step(2, 0, 4);
    return step(0, 6, 6);
}

std::uint16_t Vm::rand(bool carry) {
    return random_step(mem, carry);
}

void Vm::set_state(std::uint16_t state, std::uint16_t arg) {
    w16(slot_ + kSlotArg, arg);
    w16(slot_ + kSlotState, state);
}

// ---------------------------------------------------------------------------------------------------------------
// Slots
// ---------------------------------------------------------------------------------------------------------------
std::uint16_t Vm::alloc(std::uint32_t packed) {
    // $8CD2FD: first free slot from $28FC. The original does not check an upper bound and the 21st slot would
    // overwrite the run list $2F28; the VM stops with an error here. +7 remains set. Returns 0 if no slot is free.
    std::uint16_t x = kSlotBase;
    while (x < kList && r16(x + kSlotState) != 0) x = u16(x + kSlotSize);
    if (x >= kList) {
        fail("alle 20 Slots belegt");
        return 0;
    }
    const std::uint32_t pc = unpack(packed);
    w16(x + kSlotPc, u16(pc));
    mem[x + kSlotPc + 2u] = static_cast<std::uint8_t>(pc >> 16);
    w16(x + kSlotState, static_cast<std::uint16_t>(SlotState::Run));
    for (const std::uint16_t f : {kSlotArg, kSlotEvents, kSlotParent, kSlotEntity}) w16(x + f, 0);
    for (unsigned k = 0; k < kArgCount; ++k) {
        w16(x + kSlotLocals + 2 * k, r16(kArgs + 2 * k));
        w16(kArgs + 2 * k, 0);
    }
    for (unsigned a = kSlotLocals + 2 * kArgCount; a < kSlotSize; a += 2) w16(x + a, 0);
    return x;
}

void Vm::append(std::uint16_t x) {
    // $8CD26B
    w16(kList + list_end_, x);
    list_end_ = u16(list_end_ + 2);
    w16(kList + list_end_, 0);
}

std::uint16_t Vm::spawn(std::uint32_t packed) {
    const std::uint16_t x = alloc(packed);
    if (x) append(x);
    return x;
}

void Vm::copy_state(const Vm& from) {
    first_gap_ = from.first_gap_;
    mem = from.mem;
    error = from.error;
    slot_ = from.slot_;
    index_ = from.index_;
    pc_ = from.pc_;
    list_end_ = from.list_end_;
    save_pc_ = from.save_pc_;
    suspended_ = from.suspended_;
    continue_slot_ = from.continue_slot_;
    lo_ = from.lo_;
    hi_ = from.hi_;
    stack_ = from.stack_;
}

std::uint16_t Vm::start(std::uint16_t script, std::uint16_t actor) {
    const std::uint32_t t = kScripts + u16(script + rom16(kScripts));
    const std::uint16_t x = alloc(rom16(t) | static_cast<std::uint32_t>(rom8(t + 2)) << 16);
    if (!x) return 0;
    w16(x + kSlotEntity, actor);
    if (actor) w16(actor + kEntityRefs, u16(r16(actor + kEntityRefs) + 1));
    append(x);
    return x;
}

void Vm::start_map(int map) {
    // $8CD28E: map scripts can leave these four amounts at their default of one.
    for (const auto amount : {0x2393u, 0x23A7u, 0x23A9u, 0x23ABu}) w16(amount, 1);
    const std::uint32_t e = kMapScripts + 5u * static_cast<std::uint32_t>(map);
    const std::uint32_t packed = rom16(e) | static_cast<std::uint32_t>(rom8(e + 2)) << 16;
    // As in the original, starting does not increment the actor's holder count ($3E), but END still decrements it.
    const std::uint16_t x = alloc(packed);
    if (!x) return;
    w16(x + kSlotEntity, r16(kPlayer));
    append(x);
}

// ---------------------------------------------------------------------------------------------------------------
// Runner ($8CD3EB, states $8CD40E)
// ---------------------------------------------------------------------------------------------------------------
bool Vm::slot_ready(std::uint16_t y) {
    switch (static_cast<SlotState>(r16(y + kSlotState))) {
        case SlotState::Run:
            return true;
        case SlotState::Sleep:
            return !((r32(kTick) - r32(y + kSlotArg)) & 0x80000000u);  // $8CD41C
        case SlotState::WaitEvents: {                                  // $8CD42F
            const std::uint16_t m = r16(y + kSlotArg) & r16(y + kSlotEvents);
            if (m) w16(y + kSlotEvents, u16(m ^ r16(y + kSlotEvents)));
            return m != 0;
        }
        case SlotState::WaitChange:
            return r16(kWaitChange) != r16(y + kSlotArg);  // $8CD441
        case SlotState::WaitObject: {                      // $8CD46B
            return object_at_target(r16(y + kSlotArg));
        }
        case SlotState::WaitCamera:  // $8CD44A: low byte of $BF/$C1 as in the previous pass
            if (mem[kCamX] == mem[y + kSlotArg] && mem[kCamY] == mem[y + kSlotArg + 1u]) return true;
            mem[y + kSlotArg] = mem[kCamX];
            mem[y + kSlotArg + 1u] = mem[kCamY];
            return false;
        default:
            fail(evermore::format("Slotzustand ${:04X}", r16(y + kSlotState)));
            return false;
    }
}

void Vm::run_slot(std::uint16_t y) {
    // $8CD47B
    w16(y + kSlotState, static_cast<std::uint16_t>(SlotState::Run));
    pc_ = r16(y + kSlotPc) | static_cast<std::uint32_t>(mem[y + kSlotPc + 2u]) << 16;
    save_pc_ = true;
    continue_slot_ = true;
    step_slot();
}

void Vm::step_slot() {
    // The original runs until the slot yields; a loop that never yields (such as 04 FD FF) would hang the tick. Here
    // the VM stops with an error after kMaxStepsPerRun commands. During a suspension the pointer in $82-$84 stays
    // (pc_); the slot still contains the old one, as in the original.
    constexpr int kMaxStepsPerRun = 100000;
    int steps = 0;
    while (step() && error.empty() && !suspended_) {
        if (++steps >= kMaxStepsPerRun) {
            fail("Slot gibt nicht ab");
            break;
        }
    }
    if (!error.empty() && abandoned_) return abandon();
    if (!error.empty() || !save_pc_ || suspended_) return;
    w16(slot_ + kSlotPc, u16(pc_));
    mem[slot_ + kSlotPc + 2u] = static_cast<std::uint8_t>(pc_ >> 16);
}

void Vm::abandon() {
    const std::uint16_t entity = r16(slot_ + kSlotEntity);
    while (const std::uint16_t parent = r16(slot_ + kSlotParent)) {
        end_slot();  // puts the caller in this place in the list
        slot_ = parent;
        index_ = u16(index_ + 2);
    }
    end_slot();
    save_pc_ = continue_slot_ = redo_ = suspended_ = false;
    const std::string what = std::exchange(error, {});
    if (first_gap_.empty()) first_gap_ = what;
    abandoned_(*this, entity, what);
}

void Vm::run_list_from(std::uint16_t x) {
    for (std::uint16_t y; error.empty() && !suspended_ && (y = r16(kList + x)) != 0; x = u16(index_ + 2)) {
        index_ = x;
        slot_ = y;
        if (slot_ready(y)) run_slot(y);
    }
}

void Vm::run_slots() {
    if (suspended_) return;
    run_list_from(0);
}

void Vm::suspend() {
    suspended_ = true;
}

void Vm::resume() {
    // The command that suspended execution returns with SEC in the original: the same slot resumes, then the rest
    // of the list runs in the same pass. After restart_list (map change), the list starts from the beginning.
    if (!suspended_) return;
    if (!error.empty()) {
        if (abandoned_) abandon();
        return;
    }
    suspended_ = false;
    const bool continue_slot = continue_slot_;
    continue_slot_ = true;
    if (continue_slot) step_slot();
    if (!suspended_) run_list_from(u16(index_ + 2));
}

void Vm::call_packed(std::uint32_t packed) {
    call(packed);
}

void Vm::clear_slots() {
    constexpr std::uint16_t kFlags4B0 = kVarsA + (0x4B0 >> 3);
    mem[kFlags4B0] &= 0xFE;
    w16(kBoyEntity + kEntityRefs, 0x4000);
    w16(kDogEntity + kEntityRefs, 0x4000);
    for (std::uint16_t x = kSlotBase; x < kList; x = u16(x + kSlotSize)) w16(x + kSlotState, 0);
    list_end_ = 0;
    w16(kList, 0);
}

void Vm::reset_list() {
    list_end_ = 0;
    w16(kList, 0);
}

void Vm::find_list_end() {
    list_end_ = 0;
    while (kList + list_end_ + 2u < mem.size() && r16(kList + list_end_) != 0) list_end_ = u16(list_end_ + 2);
}

void Vm::restart_list() {
    index_ = 0xFFFE;
    save_pc_ = false;
    continue_slot_ = false;
}

void Vm::count_tick() {
    count_pass(mem);
}

void Vm::tick() {
    if (!error.empty()) return;
    count_tick();
    run_slots();
}

bool Vm::step() {
    const std::uint32_t at = pc_;
    const std::uint8_t op = fetch8();
    if (ops_[op]) {
        const bool go_on = ops_[op](*this);
        if (redo_) {
            redo_ = false;
            pc_ = at;
        }
        return go_on;
    }
    pc_ = at;
    fail(evermore::format("Befehl ${:02X} ohne Nachbau", op));
    return false;
}

// ---------------------------------------------------------------------------------------------------------------
// Commands built into the VM. Scenes register the others with set_op().
// ---------------------------------------------------------------------------------------------------------------
void Vm::jump_rel(std::int16_t off) {
    // $8CD833: target = end of command + offset; leaving $8000-$FFFF switches banks.
    std::uint32_t lo = ((pc_ & 0xFFFF) + static_cast<std::uint32_t>(off)) & 0xFFFF;
    std::uint32_t bank = pc_ >> 16;
    if (!(lo & 0x8000)) {
        lo |= 0x8000;
        bank = off < 0 ? bank - 1 : bank + 1;
    }
    pc_ = (bank & 0xFF) << 16 | lo;
}

bool Vm::sleep(std::uint16_t n) {
    // $8CD60D: continue when $0B19 >= current + n - 1; n = 0 continues immediately
    if (n == 0) return true;
    w32(slot_ + kSlotArg, r32(kTick) + n - 1);
    w16(slot_ + kSlotState, static_cast<std::uint16_t>(SlotState::Sleep));
    return false;
}

bool Vm::wait(std::uint16_t what) {
    // WAIT_DEST ($8CD62D); always yields
    if (what >= 0x2000) {
        if (!wait_figure) {
            fail("WAIT_DEST auf eine Figur ohne Nachbau");
            return false;
        }
        if (const std::uint16_t bits = wait_figure(*this, what))
            set_state(static_cast<std::uint16_t>(SlotState::WaitEvents), bits);
        return false;
    }
    if (what & 0x0100) {  // wait for a map object, only if one exists ($8CD6B7)
        const std::uint16_t i = what & 0xFF;
        if (i < object_count()) set_state(static_cast<std::uint16_t>(SlotState::WaitObject), i);
    } else if (what == 1) {  // wait for a change to $2429 ($8CD691)
        const std::uint16_t v = r16(kWaitChange);
        if (!(v & 0x8000)) set_state(static_cast<std::uint16_t>(SlotState::WaitChange), v);
    } else if (what == 2) {  // wait for the camera to stop ($8CD6A1)
        mem[slot_ + kSlotArg] = mem[kCamX];
        mem[slot_ + kSlotArg + 1u] = mem[kCamY];
        w16(slot_ + kSlotState, static_cast<std::uint16_t>(SlotState::WaitCamera));
    }
    return false;
}

bool Vm::end_slot() {
    // $8CD6CA: free the slot; if it has a caller, the caller takes its place in the list, otherwise the list shifts up.
    w16(slot_ + kSlotState, static_cast<std::uint16_t>(SlotState::Free));
    const std::uint16_t ent = r16(slot_ + kSlotEntity);
    if (ent) w16(ent + kEntityRefs, u16(r16(ent + kEntityRefs) - 1));
    index_ = u16(index_ - 2);
    if (const std::uint16_t parent = r16(slot_ + kSlotParent)) {
        w16(kList + u16(index_ + 2), parent);
        return false;
    }
    for (std::uint16_t x = u16(index_ + 2);; x = u16(x + 2)) {
        const std::uint16_t v = r16(kList + x + 2u);
        w16(kList + x, v);
        if (!v) break;
    }
    list_end_ = u16(list_end_ - 2);
    save_pc_ = false;
    return false;
}

void Vm::install_control_ops() {
    set_op(0x00, [](Vm& vm) { return vm.end_slot(); });
    set_op(0x04, [](Vm& vm) {  // SKIP ($8CD81D)
        vm.jump_rel(static_cast<std::int16_t>(vm.fetch16()));
        return true;
    });
    set_op(0x05, [](Vm& vm) {  // SKIP_BACK ($8CD811): target = start of command + byte - 256
        vm.jump_rel(static_cast<std::int16_t>(vm.fetch8() - 0x100 - 2));
        return true;
    });
    // Money: 24 bits per currency from $0AC6; the expression is the offset. IF_MONEY_GE, IF_MONEY_LT ($8CD87A,
    // $8CD8B9).
    for (const std::uint8_t op : {std::uint8_t{0x0A}, std::uint8_t{0x0B}}) {
        set_op(op, [op](Vm& vm) {
            const std::uint16_t at = u16(kMoney + vm.expr());
            const std::uint32_t price = vm.fetch24();
            const auto off = static_cast<std::int16_t>(vm.fetch16());
            const std::uint32_t money = vm.r16(at) | static_cast<std::uint32_t>(vm.mem[at + 2u]) << 16;
            if ((money >= price) == (op == 0x0A)) vm.jump_rel(off);
            return true;
        });
    }
    set_op(0x7D, [](Vm& vm) {  // TAKE_MONEY ($8CD8EA): no lower bound, as in the original
        const std::uint16_t at = u16(kMoney + vm.expr());
        const std::uint32_t price = vm.fetch24();
        const std::uint32_t money = (vm.r16(at) | static_cast<std::uint32_t>(vm.mem[at + 2u]) << 16) - price;
        vm.w16(at, u16(money));
        vm.mem[at + 2u] = static_cast<std::uint8_t>(money >> 16);
        return true;
    });
    for (const std::uint8_t op : {std::uint8_t{0x08}, std::uint8_t{0x09}}) {  // IF, IF_NOT ($8CD84E, $8CD85D)
        set_op(op, [op](Vm& vm) {
            const bool v = vm.expr() != 0;
            const auto off = static_cast<std::int16_t>(vm.fetch16());
            if (v == (op == 0x08)) vm.jump_rel(off);
            return true;
        });
    }
    for (const std::uint8_t op : {std::uint8_t{0x38}, std::uint8_t{0x3A}})
        set_op(op, [](Vm&) { return false; });  // YIELD ($8CD5F6)
    for (const std::uint8_t op : {std::uint8_t{0x39}, std::uint8_t{0x3B}})
        set_op(op, [](Vm& vm) { return vm.sleep(vm.expr()); });
    set_op(0x2E, [](Vm& vm) { return vm.wait(vm.expr()); });
    set_op(0x4E, [](Vm& vm) {  // ATTACH_ENT ($8CE1B1): replace the current slot's actor reference.
        const std::uint16_t actor = vm.expr();
        if (!vm.error.empty()) return false;
        const std::uint16_t field = vm.slot_ + kSlotEntity;
        if (const std::uint16_t previous = vm.r16(field))
            vm.w16(previous + kEntityRefs, u16(vm.r16(previous + kEntityRefs) - 1));
        if (actor) vm.w16(actor + kEntityRefs, u16(vm.r16(actor + kEntityRefs) + 1));
        vm.w16(field, actor);
        return true;
    });
    set_op(0xA7, [](Vm& vm) { return vm.sleep(vm.fetch8()); });   // $8CD600
    set_op(0xA8, [](Vm& vm) { return vm.sleep(vm.fetch16()); });  // $8CD5F8
}

void Vm::install_variable_ops() {
    const auto write_bit = [](Vm& vm, std::uint32_t base, std::uint16_t a) {
        const std::uint32_t addr = base + (a >> 3u);
        if (vm.expr())
            vm.mem[addr] |= vm.rom8(kBitMask + (a & 7u));
        else
            vm.mem[addr] &= vm.rom8(kBitClear + (a & 7u));
        return true;
    };
    set_op(0x0C, [write_bit](Vm& vm) {  // SETBIT_2258 ($8CDC27)
        return write_bit(vm, kVarsA, vm.fetch16());
    });
    set_op(0x0E, [write_bit](Vm& vm) {  // SETBIT_ARG ($8CDC05)
        return write_bit(vm, vm.slot() + kSlotLocals, vm.fetch8());
    });
    const auto write_word = [](std::uint16_t base) {  // $8CDBBA, $8CDBB5
        return [base](Vm& vm) {
            const std::uint32_t a = base + vm.fetch16();
            vm.w16(a, vm.expr());
            return true;
        };
    };
    set_op(0x18, write_word(kVarsA));
    set_op(0x19, write_word(kVarsB));
    const Op write_arg = [](Vm& vm) {  // $1A and $1E share the local-word store at $8CDB9C.
        const std::uint32_t a = u16(vm.slot() + kSlotLocals + vm.fetch8());
        vm.w16(a, vm.expr());
        return true;
    };
    set_op(0x1A, write_arg);
    set_op(0x1E, write_arg);
    // SET_TWO ($8CDB54) and STORE_2834 ($AD, $8CDB3B): two words from $2258 or $2834 = tile * 8.
    const auto set_two = [](std::uint16_t base) {
        return [base](Vm& vm) {
            const std::uint16_t x = u16(base + vm.fetch16()), y = u16(base + vm.fetch16());
            vm.w16(x, u16(vm.fetch8() << 3));
            vm.w16(y, u16(vm.fetch8() << 3));
            return true;
        };
    };
    set_op(0x1B, set_two(kVarsA));
    set_op(0xAD, set_two(kVarsB));
    set_op(0xAE, [](Vm& vm) {  // same for local words ($8CDB08)
        const std::uint32_t x = u16(vm.slot() + kSlotLocals + vm.fetch8());
        const std::uint32_t y = u16(vm.slot() + kSlotLocals + vm.fetch8());
        vm.w16(x, u16(vm.fetch8() << 3));
        vm.w16(y, u16(vm.fetch8() << 3));
        return true;
    });
}

// ---------------------------------------------------------------------------------------------------------------
// Calls
// ---------------------------------------------------------------------------------------------------------------
void Vm::call(std::uint32_t packed) {
    // $8CD7C3: the child replaces its caller in the list and runs in the same pass; END restores the caller.
    const std::uint16_t x = alloc(packed);
    if (!x) return;
    w16(x + kSlotParent, slot_);
    const std::uint16_t ent = r16(slot_ + kSlotEntity);
    w16(x + kSlotEntity, ent);
    if (ent) w16(ent + kEntityRefs, u16(r16(ent + kEntityRefs) + 1));
    w16(kList + index_, x);
    index_ = u16(index_ - 2);
}

bool Vm::call_relative(std::uint32_t op_addr, std::uint16_t off) {
    // $8CD750: target = command byte + offset, calculated in packed format. The high word gets $FFFF plus carry,
    // so the offset is always signed.
    const std::uint32_t bank = (op_addr >> 16) - 0x93;
    const std::uint32_t lo = (op_addr & 0x7FFF) | ((bank & 1) ? 0x8000 : 0);
    const std::uint32_t sum = lo + off;
    const std::uint32_t hi = ((bank >> 1) + 0xFFFF + (sum > 0xFFFF ? 1 : 0)) & 0xFF;
    call(hi << 16 | (sum & 0xFFFF));
    return false;
}

void Vm::read_args() {
    // $8CD6FE: count, then that many expressions into $0E82
    const unsigned n = fetch8();
    if (n > kArgCount) {  // more than 10 argument words would write past $0E96
        fail("mehr als 10 Argumente");
        return;
    }
    for (unsigned k = 0; k < n; ++k) w16(kArgs + 2 * k, expr());
}

Vm::Op Vm::with_args(Op plain) {
    return [plain = std::move(plain)](Vm& vm) {
        vm.read_args();
        return vm.error.empty() && plain(vm);
    };
}

void Vm::install_call_ops() {
    const Op call_new_slot = [](Vm& vm) {  // CALL_ABS24 ($8CD7E9): its own slot at the end of the list
        const std::uint16_t x = vm.alloc(vm.fetch24());
        if (!x) return false;
        const std::uint16_t ent = vm.r16(vm.slot() + kSlotEntity);
        vm.w16(x + kSlotEntity, ent);
        if (ent) vm.w16(ent + kEntityRefs, u16(vm.r16(ent + kEntityRefs) + 1));
        vm.append(x);
        return true;
    };
    const Op call_abs24 = [](Vm& vm) {  // CALL_ABS24b ($8CD7B2)
        vm.call(vm.fetch24());
        return false;
    };
    set_op(0x07, call_new_slot);
    set_op(0x29, call_abs24);
    set_op(0xAF, with_args(call_abs24));     // $8CD7AF, falls through into $29
    set_op(0xB4, with_args(call_new_slot));  // $8CD7E6, falls through into $07
    set_op(0xA4, [](Vm& vm) {                // CALL_16 ($8CD77E): index in the global script table
        const std::uint16_t id = vm.fetch16();
        const std::uint32_t t = kScripts + u16(id + vm.rom16(kScripts));
        vm.call(vm.rom16(t) | static_cast<std::uint32_t>(vm.rom8(t + 2)) << 16);
        return false;
    });
    set_op(0xA5, [](Vm& vm) {  // CALL_8_NEG ($8CD745)
        const std::uint32_t at = vm.pc() - 1;
        return vm.call_relative(at, u16(0xFF00 | vm.fetch8()));
    });
    set_op(0xA6, [](Vm& vm) {  // CALL_16_REL ($8CD729)
        const std::uint32_t at = vm.pc() - 1;
        return vm.call_relative(at, vm.fetch16());
    });
    set_op(0xB2, [](Vm& vm) {  // CALL_MULTI_R8 ($8CD735): arguments, then the call of $A5
        const std::uint32_t at = vm.pc() - 1;
        vm.read_args();
        if (!vm.error.empty()) return false;
        return vm.call_relative(at, u16(0xFF00 | vm.fetch8()));
    });
    set_op(0xB3, [](Vm& vm) {  // CALL_MULTI_R16 ($8CD71A): arguments, then the relative call
        const std::uint32_t at = vm.pc() - 1;
        vm.read_args();
        if (!vm.error.empty()) return false;
        return vm.call_relative(at, vm.fetch16());
    });
}

}  // namespace evermore::script

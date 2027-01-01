#include "sprite/anim.h"

#include <cstdio>

#include "core/bytes.h"
#include "sprite/actor_fields.h"
#include "sprite/segments.h"

namespace evermore {
namespace {

namespace f = actor_field;
using Block = std::array<std::uint8_t, ActorBlock::kSize>;

constexpr std::uint16_t kBoyEntity = 0x4E89;  // $D083ED: actors before this are secondary actors
constexpr std::size_t kEffectDone = 0x26;     // in an effect slot; no figure has $5D in its animations
constexpr std::uint16_t kSoundFirst = 0x3DE5, kSoundEnd = 0x4FE5;  // $D08926: actors with sound disabled
constexpr std::uint8_t kSoundMuted = 0x20;                         // +$14 Bit 5
constexpr std::uint8_t kBodyBankBase = 0xA9;                       // $D0841F: Bank = Opcode + $A9
constexpr std::uint8_t kFinal = 0x80;                              // Bit 7: last opcode of the tick
constexpr std::uint8_t kRunaway = 0xFF;                            // stopped_at: no end within 256 opcodes
constexpr int kMaxOps = 256;
constexpr std::uint16_t kLoopJump = 0x0100, kLoopStop = 0x0200;                // +$12 for $53
constexpr std::uint16_t kStateLoopStopped = 0x0001, kStateAnimating = 0x0040;  // +$10
constexpr std::uint16_t kField68Pending = 0x0200;
constexpr std::uint16_t kSpeedKeepsDirection = 0x0010, kState14Moving = 0x0200;
constexpr std::uint16_t kFlags4FMask = 0xFB87;
constexpr std::uint16_t kJumpCeiling = 0x0640;     // $D086F1
constexpr std::uint16_t kField44Start = 0xFFF0;    // $D08478
constexpr std::uint32_t kSoundTable = 0x8C8700;    // $8C:8700: command word per sound ID, negative means none
constexpr std::uint16_t kRow3Attributes = 0x0006;  // $90CEB0: OBJ row 3 in the attribute word
constexpr std::uint8_t kRow2 = 0x04;               // $90CEC0: OBJ row 2 as attribute and row byte

struct Vm {
    const SpriteRom& rom;
    ActorBlock& e;  // working copy for the tick
    std::uint16_t entity;
    std::uint32_t bank;
    std::uint16_t cur;  // DP $5D: past the current opcode
    AnimTick& tick;
    AnimHost* host;
    bool last = false;  // Bit 7 marks the last opcode of the tick ($9080D2 leaves carry set to 1)

    std::uint8_t byte() const { return rom.byte(bank | cur); }
    std::uint16_t word(int ahead = 0) const { return rom.word(bank | static_cast<std::uint16_t>(cur + ahead)); }
    void skip(int n) { cur = static_cast<std::uint16_t>(cur + n); }
    void jump(std::uint16_t to) {
        cur = to;
        e.set_word(f::kAnimCursor, cur);
    }
    void outside(std::uint8_t op) {
        char buf[4];
        std::snprintf(buf, sizeof buf, "%02X ", op);
        tick.outside += buf;
    }

    bool frame_op(std::uint8_t op);
    bool flow_op(std::uint8_t op);
    bool field_op(std::uint8_t op);
    bool air_op(std::uint8_t op);
    bool segment_op(std::uint8_t op);
    bool outside_op(std::uint8_t op);
    void sound(std::uint8_t op);
    bool sound_params(std::uint8_t op);
    bool muted() const { return entity >= kSoundFirst && entity < kSoundEnd && (e.bytes[f::kState14] & kSoundMuted); }
    void attack(std::uint8_t op);
    bool partner_jump();
    bool ground_jump();
    void reaction_end();
    void loop_end();
    void script_start();
};

// Waits, pictures, and no-op opcodes.
bool Vm::frame_op(std::uint8_t op) {
    if (op >= 0x01 && op <= 0x1E) {  // $D08371: wait, leaving the pointer past the opcode
        e.bytes[f::kAnimWait] = op;
        e.set_word(f::kAnimCursor, cur);
        return true;
    }
    if (op >= 0x22 && op <= 0x2B) {  // $D0841D: body, with the bank taken from the opcode
        e.bytes[f::kBodyBank] = static_cast<std::uint8_t>(op + kBodyBankBase);
        e.set_word(f::kBody, word());
        skip(2);
        return true;
    }
    switch (op) {
        case 0x00:  // $D0878F
        case 0x21:  // $D08790
            return true;
        case 0x1F: {                  // $D08381: random wait, byte 2 + (byte 1 * low byte of random value) / 256
            if (!host) return false;  // random values require a scene
            const auto range = static_cast<unsigned>(byte());
            const std::uint16_t r = host->random(last);
            const auto base = static_cast<unsigned>(rom.byte(bank | static_cast<std::uint16_t>(cur + 1)));
            skip(2);
            e.bytes[f::kAnimWait] = static_cast<std::uint8_t>(base + ((range * (r & 0xFF)) >> 8));
            e.set_word(f::kAnimCursor, cur);
            return true;
        }
        case 0x20:  // $D0835F: wait duration from the script
            e.bytes[f::kAnimWait] = byte();
            skip(1);
            e.set_word(f::kAnimCursor, cur);
            return true;
        case 0x37: {  // $908B5F: clears a word of the block
            const std::size_t at = byte();
            skip(1);
            if (at + 2 > ActorBlock::kSize) return false;
            e.set_word(at, 0);
            return true;
        }
        case 0x5F:  // $908989: the next picture of an effect that flies
            e.bytes[f::kBody] = byte();
            e.set_word(f::kBody + 1, word(1));
            skip(3);
            return host && host->fly(e);
        case 0x2C:  // $D08434: feet, three bytes
            e.bytes[f::kFeet] = byte();
            skip(1);
            e.set_word(f::kFeet + 1, word());
            skip(2);
            return true;
        default:
            return false;
    }
}

// Jumps and loops.
bool Vm::flow_op(std::uint8_t op) {
    switch (op) {
        case 0x56:                   // $D08791: alchemy icon colors, no effect in the menu ($0B27, no host here)
            if (host) return false;  // field behavior ($91CD0B) is still unimplemented
            skip(2);
            return true;
        case 0x2D:  // $D08782: jump to the loop marker
            jump(e.word(f::kAnimLoop));
            return true;
        case 0x5D:  // $908C7A: an effect's animation is over (scene/effect_script)
            e.bytes[kEffectDone] |= 2;
            return true;
        case 0x30:  // $D08AE5
            e.set_word(f::kAnimLoop, cur);
            return true;
        case 0x39: {  // $D08BC3: decrement the field counter, continue at 0, otherwise jump to the target
            const std::size_t field = byte();
            const auto left = static_cast<std::uint16_t>(e.word(field) - 1);
            if (left == 0) {
                skip(3);
                return true;
            }
            e.set_word(field, left);
            skip(1);
            cur = word();
            return true;
        }
        case 0x53:
            loop_end();
            return true;
        case 0x54:
            return partner_jump();
        case 0x3B:  // $D08BBA: jump to the target (word in the same bank)
            cur = word();
            return true;
        case 0x48:
            return ground_jump();
        default:
            return false;
    }
}

// Field writes.
bool Vm::field_op(std::uint8_t op) {
    switch (op) {
        case 0x32:  // $D08B05: field = word
            e.set_word(byte(), word(1));
            skip(3);
            return true;
        case 0x38: {  // $D08B71: zero a byte and the word after it at the offset (three bytes, e.g. a pointer)
            const std::size_t at = byte();
            for (std::size_t i = at; i < at + 3 && i < ActorBlock::kSize; ++i) e.bytes[i] = 0;
            skip(1);
            return true;
        }
        case 0x49:  // $D08832: load the palette into OBJ row 3 ($90CE9B) and select that row in the actor attributes
            tick.row_palette = word();
            e.set_word(f::kAttributes, kRow3Attributes);
            skip(2);
            return true;
        case 0x4A:  // $D08848: load OBJ palette row 2 ($90CEB5), select it in the actor attribute and row byte
            tick.row2_palette = word();
            e.bytes[f::kAttributes] = kRow2;
            e.bytes[f::kPaletteRow] = kRow2;
            skip(2);
            return true;
        case 0x50:  // $D085AD: fields +$42 and +$44
            e.set_word(f::kField42, word());
            e.set_word(f::kField44, word(2));
            skip(4);
            return true;
        case 0x4D:  // $D0848A: speed
            e.set_word(f::kSpeed, word());
            skip(2);
            return true;
        case 0x4E:  // $D0849A
            e.set_word(f::kDirection, 0);
            e.set_word(f::kState14, static_cast<std::uint16_t>(e.word(f::kState14) & ~kState14Moving));
            return true;
        case 0x4F:  // $D084AC
            reaction_end();
            return true;
        case 0x52:
            script_start();
            return true;
        case 0x5A:  // $D0844C: drawing mode
            e.bytes[f::kDrawKind] = byte();
            skip(1);
            return true;
        default:
            return false;
    }
}

// In the air.
bool Vm::air_op(std::uint8_t op) {
    switch (op) {
        case 0x43:  // $D086C8: extend the wait while airborne (16-bit increment)
            if (e.word(f::kHeight) | e.word(f::kHeight2))
                e.set_word(f::kAnimWait, static_cast<std::uint16_t>(e.word(f::kAnimWait) + 1));
            return true;
        case 0x44: {  // $9086D9: a flyer above the height of the moment glides on with this picture
            const std::optional<std::uint16_t> height = host ? host->flight_height() : std::nullopt;
            if (!height) return false;
            if (e.word(f::kHeight) >= *height)
                e.set_word(f::kAnimWait, static_cast<std::uint16_t>(e.word(f::kAnimWait) + 1));
            return true;
        }
        case 0x45:  // $D086EA: jump (raptors), upward speed = word, stop rising at height $0640
            e.set_word(f::kHeight2, cmp_negative(e.word(f::kHeight), kJumpCeiling) ? word() : 0);
            skip(2);
            return true;
        default:
            return false;
    }
}

// The segments of a figure (sprite/segments.h).
bool Vm::segment_op(std::uint8_t op) {
    if (op < 0x57 || op > 0x59) return false;
    const evermore::span<std::uint8_t> slot =
        host ? host->segment_slot(e.word(f::kSegments)) : evermore::span<std::uint8_t>{};
    if (slot.empty()) return false;
    if (op == 0x58) {  // $908880: one step; the head is where the figure hits and is hit
        const segments::Place head = segments::advance(slot, rom);
        e.set_word(f::kField42, static_cast<std::uint16_t>(head.x));
        e.set_word(f::kField44, static_cast<std::uint16_t>(head.y));
        return true;
    }
    if (op == 0x59) {  // $9088B3
        const auto operand = [this](int at) { return rom.byte(bank | static_cast<std::uint16_t>(cur + at)); };
        const auto offset = [&operand](int at) { return static_cast<std::int8_t>(operand(at)); };
        const segments::Order order{operand(0), offset(1), operand(2), operand(3), {offset(4), offset(5)}};
        skip(6);
        return segments::send(slot, order);
    }
    // $908872 ($8FC997): the number of segments, then runs of a length and the picture for so many of them.
    const std::size_t count = byte();
    skip(1);
    if (count == 0 || count > segments::kMaxSegments) return false;
    segments::set_count(slot, count);
    for (std::size_t n = 0; n < count;) {
        int run = byte();
        skip(1);
        const std::uint32_t picture = static_cast<std::uint32_t>(word()) | static_cast<std::uint32_t>(word(2) & 0xFF)
                                                                               << 16;
        skip(3);
        do segments::set_picture(slot, n++, picture);
        while (n < count && --run != 0);
    }
    return true;
}

// $D08926 (opcode $2E) and $D08953 ($2F): sound from table $8C:8700. Actors with sound disabled leave the
// operand unread. $2F plays it three quarters of the time ($80859B & $C000, carry from the preceding ASL).
void Vm::sound(std::uint8_t op) {
    if (muted()) return;
    const std::uint16_t command = rom.word(kSoundTable + 2u * byte());
    skip(1);
    const bool wanted = op == 0x2E || (host && (host->random(false) & 0xC000) != 0);
    if (!wanted || negative16(command)) {
        if (!host) outside(op);
        return;
    }
    if (!host || !host->sound(command)) outside(op);
}

// $D088C1 ($3F) and $D088F8 ($40): parameter for the next sound, command $30. $40 uses the script word.
// For $3F, a nonzero word sends the complement of the boy's charge / 4. A word of 0 sends nothing.
// With sound disabled, the word stays unread.
bool Vm::sound_params(std::uint8_t op) {
    if (muted()) return true;
    std::uint16_t value = word();
    skip(2);
    if (value == 0) return true;
    if (op == 0x3F) {
        if (!host) return false;  // another actor's block requires a scene
        const std::optional<std::uint16_t> charge = host->partner_word(kBoyEntity, ActorWord::Charge);
        if (!charge) return false;
        value = static_cast<std::uint16_t>(~(*charge >> 2));
    }
    if (!host || !host->sound_params(value)) outside(op);
    return true;
}

// $D087BF ($47, melee strike) and $D0872A ($4C, projectile).
void Vm::attack(std::uint8_t op) {
    const auto operand = [this](int at) {
        return static_cast<std::uint8_t>(rom.byte(bank | static_cast<std::uint16_t>(cur + at)));
    };
    const auto offset = [&operand](int at) { return static_cast<std::int8_t>(operand(at)); };
    if (op == 0x47) {
        const AnimStrike box{offset(0), offset(1), operand(2), operand(3)};
        skip(4);
        if (!host || !host->strike(e, box)) outside(op);
        return;
    }
    const AnimLaunch shot{word(), offset(2), offset(3), offset(4)};
    skip(5);
    if (!host || !host->launch(e, shot)) outside(op);
}

// $D08C0E (opcode $54): jump while the partner actor at +$80 stands (+$10 bit 8) and is acting (+$16 bit 6).
bool Vm::partner_jump() {
    const std::uint16_t partner = e.word(f::kPartner);
    bool taken = false;
    if (partner != 0) {
        if (!host) return false;  // another actor's block requires a scene
        const std::optional<std::uint16_t> state = host->partner_word(partner, ActorWord::State);
        const std::optional<std::uint16_t> speed = host->partner_word(partner, ActorWord::Speed);
        if (!state || !speed) return false;
        taken = (*state & 0x0100) != 0 && (*speed & 0x0040) != 0;
    }
    if (taken)
        cur = word();
    else
        skip(2);
    return true;
}

// $D08815 (Opcode $48).
bool Vm::ground_jump() {
    if (!host) return false;
    const std::optional<bool> ended = host->end_on_ground(e);
    if (!ended) return false;
    if (*ended) {
        bank = static_cast<std::uint32_t>(e.bytes[f::kAnimBank]) << 16;
        cur = e.word(f::kAnimCursor);
    }
    return true;
}

// Effects outside the animation consume the operand here and run in the scene.
bool Vm::outside_op(std::uint8_t op) {
    switch (op) {
        case 0x2E:
        case 0x2F:
            sound(op);
            return true;
        case 0x3E:  // $908AAC
            if (!host || !host->blend({word(), word(2), word(4), word(6)})) outside(op);
            skip(8);
            return true;
        case 0x3F:
        case 0x40:
            return sound_params(op);
        case 0x41:  // $D086AE: stop movement ($8FAD02 if +$3C bit 13 is set)
            if (host) {
                host->stop(e);
            } else {
                outside(op);
            }
            return true;
        case 0x42:  // $D08671: move by the operand
            if (!host) {
                outside(op);
            } else {
                const auto operand = static_cast<std::int8_t>(byte());
                host->step(e, operand);
            }
            skip(1);
            return true;
        case 0x47:
        case 0x4C:
            attack(op);
            return true;
        case 0x51:  // $D08C6C: restart the timer for the boy only ($8FB23E)
            if (entity == kBoyEntity && (!host || !host->idle_timer())) outside(op);
            return true;
        case 0x4B:  // $D0885F: $90CD7F with the operand (two bytes)
            outside(op);
            tick.palette_request = word();
            skip(2);
            return true;
        case 0x5B:  // $D085C6: operand-free field trigger. Leave its effect pending implementation.
            outside(op);
            return true;
        default:
            return false;
    }
}

// $D084AC (opcode $4F): with no HP the actor dies and the tick continues in the new script. Otherwise, and
// for the boy and dog after death ($9084B1), the hit flags clear when no damage is pending.
void Vm::reaction_end() {
    if (e.word(f::kEnded) == 0) {
        if (host && host->die(e)) {
            bank = static_cast<std::uint32_t>(e.bytes[f::kAnimBank]) << 16;
            cur = e.word(f::kAnimCursor);
            return;
        }
        if (entity < kBoyEntity) return;
    }
    if (e.word(f::kField76) == 0) e.set_word(f::kFlags, static_cast<std::uint16_t>(e.word(f::kFlags) & kFlags4FMask));
}

// $D08458 (opcode $52): start of the script.
void Vm::script_start() {
    e.set_word(f::kDrawKind, 0);
    if (e.word(f::kSpeed) & kSpeedKeepsDirection) {
        e.set_word(f::kDirection, 0);
        e.set_word(f::kState14, static_cast<std::uint16_t>(e.word(f::kState14) & ~kState14Moving));
    }
    e.set_word(f::kSpeed, 0);
    e.set_word(f::kField42, 0);
    e.set_word(f::kField44, kField44Start);
    e.set_word(f::kBody, 0);
    e.set_word(f::kBodyBank, 0);
    e.set_word(f::kFeet + 1, 0);
}

// $D083B1 (opcode $53): the actor state decides whether to jump back to the marker, report the end, or run other logic.
void Vm::loop_end() {
    if (e.word(f::kScriptCall) != 0) {
        tick.wake_slot = e.word(f::kScriptCall);  // $8CD3D9 with +$8A, then both fields become 0
        tick.wake_bits = e.word(f::kScriptArg);
        e.set_word(f::kScriptCall, 0);
        e.set_word(f::kScriptArg, 0);
    }
    const std::uint16_t flags = e.word(f::kFlags);
    if (flags & kLoopJump) return jump(e.word(f::kAnimLoop));
    if (flags & kLoopStop)
        return e.set_word(f::kState, static_cast<std::uint16_t>(e.word(f::kState) | kStateLoopStopped));
    if (e.word(f::kEnded) == 0) {
        const bool script = (e.word(f::kField68) & kField68Pending) != 0;
        if (script) e.set_word(f::kField68, static_cast<std::uint16_t>(e.word(f::kField68) & ~kField68Pending));
        const bool monster = entity < kBoyEntity;
        if ((script || monster) && (!host || !host->gone(e, script, monster))) outside(0x53);
        if (monster) return;
    }
    e.set_word(f::kState, static_cast<std::uint16_t>(e.word(f::kState) & ~kStateAnimating));
}

}  // namespace

// $9080D2: Run opcodes through the first with bit 7 set, then decrement the wait counter. The saved pointer
// advances only at 0. Until then, the opcodes after the wait run again each frame, for example a step.
// Work on a copy and commit only a complete tick.
AnimTick anim_tick(const SpriteRom& rom, ActorBlock& block, std::uint16_t entity, AnimHost* host) {
    AnimTick tick;
    ActorBlock e = block;
    Vm vm{rom, e, entity, static_cast<std::uint32_t>(e.bytes[f::kAnimBank]) << 16, 0, tick, host};
    vm.e.set_word(f::kAnimTicks, static_cast<std::uint16_t>(vm.e.word(f::kAnimTicks) + 1));
    vm.cur = vm.e.word(f::kAnimCursor);
    bool ended = false;
    for (int n = 0; n < kMaxOps && !ended; ++n) {
        const std::uint8_t op = vm.byte();
        vm.skip(1);
        const std::uint8_t code = op & ~kFinal;
        vm.last = (op & kFinal) != 0;
        if (!vm.frame_op(code) && !vm.flow_op(code) && !vm.field_op(code) && !vm.air_op(code) && !vm.segment_op(code) &&
            !vm.outside_op(code)) {
            tick.complete = false;
            tick.stopped_at = code;
            return tick;
        }
        ended = (op & kFinal) != 0;
    }
    if (!ended) {
        tick.complete = false;
        tick.stopped_at = kRunaway;
        return tick;
    }
    if (--e.bytes[f::kAnimWait] == 0) {
        e.bytes[f::kAnimWait] = 1;
        vm.e.set_word(f::kAnimCursor, vm.cur);
    }
    block = e;
    return tick;
}

// Reads of words beyond the block yield 0 and writes do nothing (opcodes $32 and $39 can name any field).
std::uint16_t ActorBlock::word(std::size_t at) const {
    return at + 1 < kSize ? peek_u16(bytes, at) : 0;
}
void ActorBlock::set_word(std::size_t at, std::uint16_t v) {
    if (at + 1 < kSize) write_u16(bytes, at, v);
}
std::uint16_t ActorBlock::get(ActorWord w) const {
    return word(f::at(w));
}
void ActorBlock::set(ActorWord w, std::uint16_t v) {
    set_word(f::at(w), v);
}
std::uint16_t ActorBlock::x() const {
    return get(ActorWord::X);
}
std::uint16_t ActorBlock::y() const {
    return get(ActorWord::Y);
}
void ActorBlock::set_position(std::uint16_t nx, std::uint16_t ny) {
    write_u16(bytes, f::kX, nx);
    write_u16(bytes, f::kY, ny);
}
std::uint8_t ActorBlock::facing() const {
    return bytes[f::kFacing];
}
std::uint32_t ActorBlock::body() const {
    return peek_u24(bytes, f::kBody);
}
std::uint32_t ActorBlock::feet() const {
    return peek_u24(bytes, f::kFeet);
}
std::uint32_t ActorBlock::script() const {
    return static_cast<std::uint32_t>(bytes[f::kAnimBank]) << 16 | word(f::kAnimCursor);
}
// $90817B: Pointer and loop marker to the start, tick counter 0, bank, wait 1.
bool ActorBlock::switch_script(std::uint32_t s) {
    if (static_cast<std::uint16_t>(s) == get(ActorWord::AnimLoop) && (s >> 16) == (script() >> 16)) return false;
    start_script(s);
    return true;
}

void ActorBlock::start_script(std::uint32_t s) {
    write_u16(bytes, f::kAnimLoop, static_cast<std::uint16_t>(s));
    write_u16(bytes, f::kAnimCursor, static_cast<std::uint16_t>(s));
    write_u16(bytes, f::kAnimTicks, 0);
    bytes[f::kAnimBank] = static_cast<std::uint8_t>(s >> 16);
    bytes[f::kAnimWait] = 1;
}
Actor ActorBlock::actor(std::uint16_t prio_flag) const {
    return actor_from_bytes(bytes, 0, prio_flag);
}

}  // namespace evermore

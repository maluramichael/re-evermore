#include "sprite/anim.h"

#include <cstdio>

#include "core/bytes.h"
#include "sprite/actor_fields.h"

namespace evermore {
namespace {

namespace f = actor_field;
using Block = std::array<std::uint8_t, ActorBlock::kSize>;

constexpr std::uint16_t kBoyEntity = 0x4E89;                       // $D083ED: Figuren davor sind Nebenfiguren
constexpr std::uint16_t kSoundFirst = 0x3DE5, kSoundEnd = 0x4FE5;  // $D08926: Figuren mit Tonsperre
constexpr std::uint8_t kSoundMuted = 0x20;                         // +$14 Bit 5
constexpr std::uint8_t kBodyBankBase = 0xA9;                       // $D0841F: Bank = Opcode + $A9
constexpr std::uint8_t kFinal = 0x80;                              // Bit 7: letzter Opcode des Takts
constexpr std::uint8_t kRunaway = 0xFF;                            // stopped_at: kein Ende in 256 Opcodes
constexpr int kMaxOps = 256;
constexpr std::uint16_t kLoopJump = 0x0100, kLoopStop = 0x0200;                // +$12 für $53
constexpr std::uint16_t kStateLoopStopped = 0x0001, kStateAnimating = 0x0040;  // +$10
constexpr std::uint16_t kField68Pending = 0x0200;
constexpr std::uint16_t kSpeedKeepsDirection = 0x0010, kState14Moving = 0x0200;
constexpr std::uint16_t kFlags4FMask = 0xFB87;
constexpr std::uint16_t kField44Start = 0xFFF0;  // $D08478

struct Vm {
    const SpriteRom& rom;
    Block& e;
    std::uint16_t entity;
    std::uint32_t bank;
    std::uint16_t cur;  // DP $5D: hinter dem laufenden Opcode
    AnimTick& tick;
    AnimMotion* motion;

    std::uint8_t byte() const { return rom.byte(bank | cur); }
    std::uint16_t word(int ahead = 0) const { return rom.word(bank | static_cast<std::uint16_t>(cur + ahead)); }
    std::uint16_t get16(std::size_t at) const { return at + 1 < e.size() ? f::get16(e, at) : 0; }
    void set8(std::size_t at, std::uint8_t v) {
        if (at < e.size()) e[at] = v;
    }
    void set16(std::size_t at, std::uint16_t v) {
        if (at + 1 < e.size()) write_u16(e, at, v);
    }
    void skip(int n) { cur = static_cast<std::uint16_t>(cur + n); }
    void jump(std::uint16_t to) {
        cur = to;
        set16(f::kAnimCursor, cur);
    }
    // Der Handler sieht den Block des Takts als ActorBlock; Zeiger und Bank des Skripts bleiben Sache der VM.
    template <typename Fn>
    void with_block(Fn fn) {
        ActorBlock b;
        b.bytes = e;
        fn(b);
        e = b.bytes;
    }
    void outside(std::uint8_t op) {
        char buf[4];
        std::snprintf(buf, sizeof buf, "%02X ", op);
        tick.outside += buf;
    }

    bool frame_op(std::uint8_t op);
    bool flow_op(std::uint8_t op);
    bool field_op(std::uint8_t op);
    bool outside_op(std::uint8_t op);
    void loop_end();
    void script_start();
};

// Warten, Bilder, leere Opcodes.
bool Vm::frame_op(std::uint8_t op) {
    if (op >= 0x01 && op <= 0x1E) {  // $D08371: warten, Zeiger bleibt hinter dem Opcode
        e[f::kAnimWait] = op;
        set16(f::kAnimCursor, cur);
        return true;
    }
    if (op >= 0x22 && op <= 0x2B) {  // $D0841D: Körper, Bank aus dem Opcode
        e[f::kBodyBank] = static_cast<std::uint8_t>(op + kBodyBankBase);
        set16(f::kBody, word());
        skip(2);
        return true;
    }
    switch (op) {
        case 0x00:  // $D0878F
        case 0x21:  // $D08790
            return true;
        case 0x20:  // $D0835F: Wartezeit aus dem Skript
            e[f::kAnimWait] = byte();
            skip(1);
            set16(f::kAnimCursor, cur);
            return true;
        case 0x2C:  // $D08434: Füße, drei Byte
            e[f::kFeet] = byte();
            skip(1);
            set16(f::kFeet + 1, word());
            skip(2);
            return true;
        default:
            return false;
    }
}

// Sprünge und Schleifen.
bool Vm::flow_op(std::uint8_t op) {
    switch (op) {
        case 0x2D:  // $D08782: zur Schleifenmarke
            jump(get16(f::kAnimLoop));
            return true;
        case 0x30:  // $D08AE5
            set16(f::kAnimLoop, cur);
            return true;
        case 0x39: {  // $D08BC3: Zähler im Feld herunter, bei 0 weiter, sonst Sprung zum Ziel
            const std::size_t field = byte();
            const auto left = static_cast<std::uint16_t>(get16(field) - 1);
            if (left == 0) {
                skip(3);
                return true;
            }
            set16(field, left);
            skip(1);
            cur = word();
            return true;
        }
        case 0x53:
            loop_end();
            return true;
        case 0x54:  // $D08C0E: Sprung abhängig von der Partnerfigur +$80 (fremder Block)
            if (get16(f::kPartner) != 0) return false;
            skip(2);
            return true;
        default:
            return false;
    }
}

// Felder setzen.
bool Vm::field_op(std::uint8_t op) {
    switch (op) {
        case 0x32:  // $D08B05: Feld = Wort
            set16(byte(), word(1));
            skip(3);
            return true;
        case 0x43:  // $D086C8: in der Luft Wartezeit verlängern (16-Bit-Erhöhung)
            if (get16(f::kHeight) | get16(f::kHeight2))
                set16(f::kAnimWait, static_cast<std::uint16_t>(get16(f::kAnimWait) + 1));
            return true;
        case 0x4D:  // $D0848A: Tempo
            set16(f::kSpeed, word());
            skip(2);
            return true;
        case 0x4E:  // $D0849A
            set16(f::kDirection, 0);
            set16(f::kState14, static_cast<std::uint16_t>(get16(f::kState14) & ~kState14Moving));
            return true;
        case 0x4F:  // $D084AC
            if (get16(f::kEnded) != 0 && get16(f::kField76) == 0)
                set16(f::kFlags, static_cast<std::uint16_t>(get16(f::kFlags) & kFlags4FMask));
            return true;
        case 0x52:
            script_start();
            return true;
        case 0x5A:  // $D0844C: Zeichenart
            e[f::kDrawKind] = byte();
            skip(1);
            return true;
        default:
            return false;
    }
}

// Wirkungen außerhalb der Animation: nur der Operand wird verbraucht.
bool Vm::outside_op(std::uint8_t op) {
    switch (op) {
        case 0x2E:  // $D08926: Ton; Figuren mit Tonsperre lesen den Operanden nicht
            if (entity >= kSoundFirst && entity < kSoundEnd && (e[f::kState14] & kSoundMuted)) return true;
            outside(op);
            skip(1);
            return true;
        case 0x41:  // $D086AE: Bewegung stoppen ($8FAD02, wenn +$3C Bit 13)
            if (motion) {
                with_block([&](ActorBlock& b) { motion->stop(b); });
            } else {
                outside(op);
            }
            return true;
        case 0x42:  // $D08671: Bewegung um den Operanden
            if (!motion) {
                outside(op);
            } else {
                const auto operand = static_cast<std::int8_t>(byte());
                with_block([&](ActorBlock& b) { motion->step(b, operand); });
            }
            skip(1);
            return true;
        case 0x4B:  // $D0885F: $90CD7F mit dem Operanden (zwei Byte)
            outside(op);
            skip(op == 0x42 ? 1 : 2);
            return true;
        default:
            return false;
    }
}

// $D08458 (Opcode $52): Skriptanfang.
void Vm::script_start() {
    set16(f::kDrawKind, 0);
    if (get16(f::kSpeed) & kSpeedKeepsDirection) {
        set16(f::kDirection, 0);
        set16(f::kState14, static_cast<std::uint16_t>(get16(f::kState14) & ~kState14Moving));
    }
    set16(f::kSpeed, 0);
    set16(f::kField42, 0);
    set16(f::kField44, kField44Start);
    set16(f::kBody, 0);
    set16(f::kBodyBank, 0);
    set16(f::kFeet + 1, 0);
}

// $D083B1 (Opcode $53): Schleife je nach Figurenzustand: zurück zur Marke, Ende melden oder fremde Logik.
void Vm::loop_end() {
    if (get16(f::kScriptCall) != 0) {
        outside(0x53);  // $8CD3D9 mit +$8A, danach beide Felder 0
        set16(f::kScriptCall, 0);
        set16(f::kScriptArg, 0);
    }
    const std::uint16_t flags = get16(f::kFlags);
    if (flags & kLoopJump) return jump(get16(f::kAnimLoop));
    if (flags & kLoopStop) return set16(f::kState, static_cast<std::uint16_t>(get16(f::kState) | kStateLoopStopped));
    if (get16(f::kEnded) == 0) {
        if (get16(f::kField68) & kField68Pending) {
            set16(f::kField68, static_cast<std::uint16_t>(get16(f::kField68) & ~kField68Pending));
            outside(0x53);  // $8CD232
        }
        if (entity < kBoyEntity) return outside(0x53);  // $8FB28F
    }
    set16(f::kState, static_cast<std::uint16_t>(get16(f::kState) & ~kStateAnimating));
}

}  // namespace

// $9080D2: Opcodes bis zu einem mit Bit 7; dann Wartezähler herunter, und erst bei 0 rückt der gespeicherte Zeiger
// vor (bis dahin laufen die Opcodes hinter dem Warten in jedem Bild erneut, z. B. ein Schritt). Gearbeitet wird
// auf einer Kopie, übernommen nur ein ganzer Takt.
AnimTick anim_tick(const SpriteRom& rom, ActorBlock& block, std::uint16_t entity, AnimMotion* motion) {
    AnimTick tick;
    Block e = block.bytes;
    Vm vm{rom, e, entity, static_cast<std::uint32_t>(e[f::kAnimBank]) << 16, 0, tick, motion};
    vm.set16(f::kAnimTicks, static_cast<std::uint16_t>(vm.get16(f::kAnimTicks) + 1));
    vm.cur = vm.get16(f::kAnimCursor);
    bool ended = false;
    for (int n = 0; n < kMaxOps && !ended; ++n) {
        const std::uint8_t op = vm.byte();
        vm.skip(1);
        const std::uint8_t code = op & ~kFinal;
        if (!vm.frame_op(code) && !vm.flow_op(code) && !vm.field_op(code) && !vm.outside_op(code)) {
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
    if (--e[f::kAnimWait] == 0) {
        e[f::kAnimWait] = 1;
        vm.set16(f::kAnimCursor, vm.cur);
    }
    block.bytes = e;
    return tick;
}

std::uint16_t ActorBlock::get(ActorWord w) const {
    return f::get16(bytes, static_cast<std::size_t>(w));
}
void ActorBlock::set(ActorWord w, std::uint16_t v) {
    write_u16(bytes, static_cast<std::size_t>(w), v);
}
std::uint16_t ActorBlock::x() const {
    return f::get16(bytes, f::kX);
}
std::uint16_t ActorBlock::y() const {
    return f::get16(bytes, f::kY);
}
void ActorBlock::set_position(std::uint16_t nx, std::uint16_t ny) {
    write_u16(bytes, f::kX, nx);
    write_u16(bytes, f::kY, ny);
}
std::uint8_t ActorBlock::facing() const {
    return bytes[f::kFacing];
}
std::uint32_t ActorBlock::body() const {
    return f::get24(bytes, f::kBody);
}
std::uint32_t ActorBlock::feet() const {
    return f::get24(bytes, f::kFeet);
}
std::uint32_t ActorBlock::script() const {
    return static_cast<std::uint32_t>(bytes[f::kAnimBank]) << 16 | f::get16(bytes, f::kAnimCursor);
}
// $90817B: Zeiger und Schleifenmarke auf den Anfang, Taktzähler 0, Bank, Warten 1.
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

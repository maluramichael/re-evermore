#include "sprite/anim.h"

#include <cstdio>

namespace evermore {
namespace {

// Felder des Figurenblocks (docs/sprites.md "Entity block").
constexpr std::size_t kCursor = 0x00, kBank = 0x02, kLoop = 0x03, kWait = 0x05, kBody = 0x06, kBodyBank = 0x08;
constexpr std::size_t kFeet = 0x09, kTicks = 0x0E, kState = 0x10, kFlags = 0x12, kState14 = 0x14, kSpeed = 0x16;
constexpr std::size_t kDirection = 0x2E, kEnded = 0x2A, kField42 = 0x42, kField44 = 0x44, kField68 = 0x68;
constexpr std::size_t kField76 = 0x76, kPartner = 0x80, kDrawKind = 0x82, kScriptCall = 0x88, kScriptArg = 0x8A;
constexpr std::uint16_t kBoyEntity = 0x4E89;                       // $D083ED
constexpr std::uint16_t kSoundFirst = 0x3DE5, kSoundEnd = 0x4FE5;  // $D08926
constexpr std::uint8_t kBodyBankBase = 0xA9;                       // $D0841F: Bank = Opcode + $A9

struct Vm {
    const SpriteRom& rom;
    ActorBlock& e;
    std::uint16_t entity;
    std::uint32_t bank;
    std::uint16_t cur;  // DP $5D: hinter dem laufenden Opcode
    AnimTick& tick;

    std::uint8_t byte() { return rom.byte(bank | cur); }
    std::uint16_t word() { return rom.word(bank | cur); }
    std::uint16_t get16(std::size_t at) const {
        return at + 1 < e.size() ? static_cast<std::uint16_t>(e[at] | e[at + 1] << 8) : 0;
    }
    void set8(std::size_t at, std::uint8_t v) {
        if (at < e.size()) e[at] = v;
    }
    void set16(std::size_t at, std::uint16_t v) {
        set8(at, static_cast<std::uint8_t>(v));
        set8(at + 1, static_cast<std::uint8_t>(v >> 8));
    }
    void skip(int n) { cur = static_cast<std::uint16_t>(cur + n); }
    void outside(std::uint8_t op) {
        char buf[4];
        std::snprintf(buf, sizeof buf, "%02X ", op);
        tick.outside += buf;
    }
    void unsupported(std::uint8_t op) {
        tick.complete = false;
        tick.stopped_at = op;
    }
    void run(std::uint8_t op);
    void loop_end();  // $D083B1
};

// $D083B1 (Opcode $53): Schleife je nach Figurenzustand: zurück zur Marke, Ende melden oder fremde Logik.
void Vm::loop_end() {
    if (get16(kScriptCall) != 0) {
        outside(0x53);  // $8CD3D9 mit +$8A, danach beide Felder 0
        set16(kScriptCall, 0);
        set16(kScriptArg, 0);
    }
    const std::uint16_t flags = get16(kFlags);
    if (flags & 0x0100) {
        cur = get16(kLoop);
        set16(kCursor, cur);
        return;
    }
    if (flags & 0x0200) return set16(kState, static_cast<std::uint16_t>(get16(kState) | 0x0001));  // $D08409
    if (get16(kEnded) == 0) {
        if (get16(kField68) & 0x0200) {
            set16(kField68, static_cast<std::uint16_t>(get16(kField68) & 0xFDFF));
            outside(0x53);  // $8CD232
        }
        if (entity < kBoyEntity) return outside(0x53);  // $8FB28F
    }
    set16(kState, static_cast<std::uint16_t>(get16(kState) & 0xFFBF));
}

void Vm::run(std::uint8_t op) {
    if (op >= 0x01 && op <= 0x1E) {  // $D08371: warten, Zeiger bleibt hinter dem Opcode
        e[kWait] = op;
        return set16(kCursor, cur);
    }
    if (op >= 0x22 && op <= 0x2B) {  // $D0841D: Körper, Bank aus dem Opcode
        e[kBodyBank] = static_cast<std::uint8_t>(op + kBodyBankBase);
        set16(kBody, word());
        return skip(2);
    }
    switch (op) {
        case 0x00:
        case 0x21:
            return;
        case 0x20:  // $D0835F: Wartezeit aus dem Skript
            e[kWait] = byte();
            skip(1);
            return set16(kCursor, cur);
        case 0x2C:  // $D08434: Füße, drei Byte
            e[kFeet] = byte();
            skip(1);
            set16(kFeet + 1, word());
            return skip(2);
        case 0x2D:  // $D08782: zur Schleifenmarke
            cur = get16(kLoop);
            return set16(kCursor, cur);
        case 0x2E:  // $D08926: Ton; Figuren mit +$14 Bit 5 überspringen ihn, ohne den Operanden zu lesen
            if (entity >= kSoundFirst && entity < kSoundEnd && (e[kState14] & 0x20)) return;
            outside(op);
            return skip(1);
        case 0x30:  // $D08AE5
            return set16(kLoop, cur);
        case 0x32:  // $D08B05: Feld = Wort
            set16(byte(), static_cast<std::uint16_t>(rom.word(bank | static_cast<std::uint16_t>(cur + 1))));
            return skip(3);
        case 0x39: {  // $D08BC3: Zähler im Feld herunter, bei 0 weiter, sonst Sprung zum Ziel
            const std::size_t field = byte();
            const auto left = static_cast<std::uint16_t>(get16(field) - 1);
            if (left == 0) return skip(3);
            set16(field, left);
            skip(1);
            cur = word();
            return;
        }
        case 0x41:  // $D086AE: Bewegung stoppen ($8FAD02, wenn +$3C Bit 13)
            return outside(op);
        case 0x42:  // $D08671: Bewegung um den Operanden
            outside(op);
            return skip(1);
        case 0x43:  // $D086C8: in der Luft Wartezeit verlängern
            if (get16(0x1E) | get16(0x20)) set16(kWait, static_cast<std::uint16_t>(get16(kWait) + 1));  // 16 Bit
            return;
        case 0x4B:  // $D0885F: $90CD7F mit dem Operanden
            outside(op);
            return skip(2);
        case 0x4D:  // $D0848A: Tempo
            set16(kSpeed, word());
            return skip(2);
        case 0x4E:  // $D0849A
            set16(kDirection, 0);
            return set16(kState14, static_cast<std::uint16_t>(get16(kState14) & 0xFDFF));
        case 0x4F:  // $D084AC
            if (get16(kEnded) != 0 && get16(kField76) == 0)
                set16(kFlags, static_cast<std::uint16_t>(get16(kFlags) & 0xFB87));
            return;
        case 0x52:  // $D08458: Skriptanfang
            set16(kDrawKind, 0);
            if (get16(kSpeed) & 0x0010) {
                set16(kDirection, 0);
                set16(kState14, static_cast<std::uint16_t>(get16(kState14) & 0xFDFF));
            }
            set16(kSpeed, 0);
            set16(kField42, 0);
            set16(kField44, 0xFFF0);
            set16(kBody, 0);
            set16(kBodyBank, 0);
            return set16(0x0A, 0);
        case 0x53:
            return loop_end();
        case 0x54:  // $D08C0E: Sprung abhängig von der Partnerfigur +$80
            if (get16(kPartner) != 0) return unsupported(op);
            return skip(2);
        case 0x5A:  // $D0844C: Zeichenart
            e[kDrawKind] = byte();
            return skip(1);
        default:
            return unsupported(op);
    }
}

}  // namespace

// $9080D2: Opcodes bis zu einem mit Bit 7; dann Wartezähler herunter, und erst bei 0 rückt der gespeicherte Zeiger
// vor (bis dahin laufen die Opcodes hinter dem Warten in jedem Bild erneut, z. B. ein Schritt).
AnimTick anim_tick(const SpriteRom& rom, ActorBlock& block, std::uint16_t entity) {
    AnimTick tick;
    Vm vm{rom, block, entity, static_cast<std::uint32_t>(block[kBank]) << 16, 0, tick};
    vm.set16(kTicks, static_cast<std::uint16_t>(vm.get16(kTicks) + 1));
    vm.cur = vm.get16(kCursor);
    for (int guard = 0; guard < 256; ++guard) {
        const std::uint8_t op = vm.byte();
        vm.skip(1);
        vm.run(op & 0x7F);
        if (!tick.complete) return tick;
        if (op & 0x80) break;
    }
    if (--block[kWait] == 0) {
        block[kWait] = 1;
        vm.set16(kCursor, vm.cur);
    }
    return tick;
}

Actor actor_from_block(const ActorBlock& block) {
    return actor_from_bytes(block, 0);
}

}  // namespace evermore

#include "sprite/anim.h"

#include <cstdio>

#include "core/bytes.h"
#include "sprite/actor_fields.h"
#include "sprite/segments.h"

namespace evermore {
namespace {

namespace f = actor_field;
using Block = std::array<std::uint8_t, ActorBlock::kSize>;

constexpr std::uint16_t kBoyEntity = 0x4E89;  // $D083ED: Figuren davor sind Nebenfiguren
constexpr std::size_t kEffectDone = 0x26;     // in an effect slot; no figure has $5D in its animations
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
constexpr std::uint16_t kJumpCeiling = 0x0640;     // $D086F1
constexpr std::uint16_t kField44Start = 0xFFF0;    // $D08478
constexpr std::uint32_t kSoundTable = 0x8C8700;    // $8C:8700: Kommandowort je Klangnummer, negativ = keiner
constexpr std::uint16_t kRow3Attributes = 0x0006;  // $90CEB0: OBJ-Zeile 3 im Attributwort
constexpr std::uint8_t kRow2 = 0x04;               // $90CEC0: OBJ-Zeile 2 als Attribut- und Zeilenbyte

struct Vm {
    const SpriteRom& rom;
    ActorBlock& e;  // Arbeitskopie des Takts
    std::uint16_t entity;
    std::uint32_t bank;
    std::uint16_t cur;  // DP $5D: hinter dem laufenden Opcode
    AnimTick& tick;
    AnimHost* host;
    bool last = false;  // Opcode mit Bit 7: der letzte des Takts (der Verteiler $9080D2 hinterlässt dann Übertrag 1)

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

// Warten, Bilder, leere Opcodes.
bool Vm::frame_op(std::uint8_t op) {
    if (op >= 0x01 && op <= 0x1E) {  // $D08371: warten, Zeiger bleibt hinter dem Opcode
        e.bytes[f::kAnimWait] = op;
        e.set_word(f::kAnimCursor, cur);
        return true;
    }
    if (op >= 0x22 && op <= 0x2B) {  // $D0841D: Körper, Bank aus dem Opcode
        e.bytes[f::kBodyBank] = static_cast<std::uint8_t>(op + kBodyBankBase);
        e.set_word(f::kBody, word());
        skip(2);
        return true;
    }
    switch (op) {
        case 0x00:  // $D0878F
        case 0x21:  // $D08790
            return true;
        case 0x1F: {  // $D08381: zufällige Wartezeit, Byte 2 + (Byte 1 * unteres Byte des Zufalls) / 256
            if (!host) return false;  // ohne Szene kein Zufall
            const auto range = static_cast<unsigned>(byte());
            const std::uint16_t r = host->random(last);
            const auto base = static_cast<unsigned>(rom.byte(bank | static_cast<std::uint16_t>(cur + 1)));
            skip(2);
            e.bytes[f::kAnimWait] = static_cast<std::uint8_t>(base + ((range * (r & 0xFF)) >> 8));
            e.set_word(f::kAnimCursor, cur);
            return true;
        }
        case 0x20:  // $D0835F: Wartezeit aus dem Skript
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
        case 0x2C:  // $D08434: Füße, drei Byte
            e.bytes[f::kFeet] = byte();
            skip(1);
            e.set_word(f::kFeet + 1, word());
            skip(2);
            return true;
        default:
            return false;
    }
}

// Sprünge und Schleifen.
bool Vm::flow_op(std::uint8_t op) {
    switch (op) {
        case 0x56:  // $D08791: Farbwahl der Alchemie-Symbole, im Menü ($0B27, hier ohne host) wirkungslos
            if (host) return false;  // auf dem Feld ($91CD0B) noch ohne Nachbau
            skip(2);
            return true;
        case 0x2D:  // $D08782: zur Schleifenmarke
            jump(e.word(f::kAnimLoop));
            return true;
        case 0x5D:  // $908C7A: an effect's animation is over (scene/effect_script)
            e.bytes[kEffectDone] |= 2;
            return true;
        case 0x30:  // $D08AE5
            e.set_word(f::kAnimLoop, cur);
            return true;
        case 0x39: {  // $D08BC3: Zähler im Feld herunter, bei 0 weiter, sonst Sprung zum Ziel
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
        case 0x3B:  // $D08BBA: Sprung zum Ziel (Wort in derselben Bank)
            cur = word();
            return true;
        case 0x48:
            return ground_jump();
        default:
            return false;
    }
}

// Felder setzen.
bool Vm::field_op(std::uint8_t op) {
    switch (op) {
        case 0x32:  // $D08B05: Feld = Wort
            e.set_word(byte(), word(1));
            skip(3);
            return true;
        case 0x38: {  // $D08B71: ein Byte und das Wort dahinter ab dem Versatz auf 0 (drei Byte, z. B. ein Zeiger)
            const std::size_t at = byte();
            for (std::size_t i = at; i < at + 3 && i < ActorBlock::kSize; ++i) e.bytes[i] = 0;
            skip(1);
            return true;
        }
        case 0x49:  // $D08832: Palette in OBJ-Zeile 3 ($90CE9B), Attributwort der Figur auf diese Zeile
            tick.row_palette = word();
            e.set_word(f::kAttributes, kRow3Attributes);
            skip(2);
            return true;
        case 0x4A:  // $D08848: Palette in OBJ-Zeile 2 ($90CEB5), Attribut und Zeilenbyte der Figur auf diese Zeile
            tick.row2_palette = word();
            e.bytes[f::kAttributes] = kRow2;
            e.bytes[f::kPaletteRow] = kRow2;
            skip(2);
            return true;
        case 0x50:  // $D085AD: die Felder +$42 und +$44
            e.set_word(f::kField42, word());
            e.set_word(f::kField44, word(2));
            skip(4);
            return true;
        case 0x4D:  // $D0848A: Tempo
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
        case 0x5A:  // $D0844C: Zeichenart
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
        case 0x43:  // $D086C8: in der Luft Wartezeit verlängern (16-Bit-Erhöhung)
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
        case 0x45:  // $D086EA: Absprung (Raptoren): Steigen = Wort, ab Höhe $0640 nicht höher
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

// $D08926 (Opcode $2E) und $D08953 ($2F): Klang aus der Tabelle $8C:8700; Figuren mit Tonsperre lesen den Operanden
// nicht. $2F spielt ihn nur zu drei Vierteln ($80859B & $C000, Übertrag aus dem ASL davor).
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

// $D088C1 ($3F) und $D088F8 ($40): Parameter für den nächsten Klang, Kommando $30. $40 nimmt das Wort des Skripts, $3F
// bei einem Wort ungleich 0 das Komplement der Ladung des Jungen / 4; 0 schickt nichts. Mit Tonsperre bleibt das Wort
// ungelesen.
bool Vm::sound_params(std::uint8_t op) {
    if (muted()) return true;
    std::uint16_t value = word();
    skip(2);
    if (value == 0) return true;
    if (op == 0x3F) {
        if (!host) return false;  // fremder Block ohne Szene
        const std::optional<std::uint16_t> charge = host->partner_word(kBoyEntity, ActorWord::Charge);
        if (!charge) return false;
        value = static_cast<std::uint16_t>(~(*charge >> 2));
    }
    if (!host || !host->sound_params(value)) outside(op);
    return true;
}

// $D087BF ($47, Hieb) und $D0872A ($4C, Geschoss).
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

// $D08C0E (Opcode $54): Sprung, solange die Partnerfigur +$80 steht (+$10 Bit 8) und ihre Aktion läuft (+$16 Bit 6).
bool Vm::partner_jump() {
    const std::uint16_t partner = e.word(f::kPartner);
    bool taken = false;
    if (partner != 0) {
        if (!host) return false;  // fremder Block ohne Szene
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

// Wirkungen außerhalb der Animation: der Operand wird verbraucht, ausführen tut sie die Szene.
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
        case 0x41:  // $D086AE: Bewegung stoppen ($8FAD02, wenn +$3C Bit 13)
            if (host) {
                host->stop(e);
            } else {
                outside(op);
            }
            return true;
        case 0x42:  // $D08671: Bewegung um den Operanden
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
        case 0x51:  // $D08C6C: nur beim Jungen, Zeitgeber neu ($8FB23E)
            if (entity == kBoyEntity && (!host || !host->idle_timer())) outside(op);
            return true;
        case 0x4B:  // $D0885F: $90CD7F mit dem Operanden (zwei Byte)
            outside(op);
            tick.palette_request = word();
            skip(2);
            return true;
        default:
            return false;
    }
}

// $D084AC (Opcode $4F): ohne HP stirbt die Figur und der Takt läuft im neuen Skript weiter; sonst (und für Junge und
// Hund nach ihrem Tod, $9084B1) fallen die Trefferflags, wenn kein Schaden mehr ansteht.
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

// $D08458 (Opcode $52): Skriptanfang.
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

// $D083B1 (Opcode $53): Schleife je nach Figurenzustand: zurück zur Marke, Ende melden oder fremde Logik.
void Vm::loop_end() {
    if (e.word(f::kScriptCall) != 0) {
        tick.wake_slot = e.word(f::kScriptCall);  // $8CD3D9 mit +$8A, danach beide Felder 0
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

// $9080D2: Opcodes bis zu einem mit Bit 7; dann Wartezähler herunter, und erst bei 0 rückt der gespeicherte Zeiger
// vor (bis dahin laufen die Opcodes hinter dem Warten in jedem Bild erneut, z. B. ein Schritt). Gearbeitet wird
// auf einer Kopie, übernommen nur ein ganzer Takt.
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

// Wörter jenseits des Blocks (Opcodes $32 und $39 nennen beliebige Felder) lesen 0 und schreiben nichts.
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
// $90817B: Zeiger und Schleifenmarke auf den Anfang, Taktzähler 0, Bank, Warten 1.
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

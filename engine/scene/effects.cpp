#include "scene/effects.h"

#include <algorithm>
#include "core/format.h"

#include "script/memory.h"
#include "script/vm.h"
#include "sprite/actor_word.h"

namespace evermore {
namespace {

using namespace effect_list;

// Versätze eines Platzes (Kopf von effects.h).
constexpr unsigned kAnimBank = 0x02, kAnimLoop = 0x03, kAnimWait = 0x05, kBody = 0x06, kAttributes = 0x0C;
constexpr unsigned kAnimTicks = 0x0E, kOwner = 0x10, kLevel = 0x12, kX = 0x14, kY = 0x16, kHeight = 0x18;
constexpr unsigned kFacing = 0x1A, kLife = 0x1E, kVx = 0x20, kVy = 0x22, kRise = 0x24, kFlight = 0x26;
constexpr unsigned kPower = 0x28, kKind = 0x2A;

// Arten des Anlegens (Satz +$08) und des Takts (+$0C), Sprungtabelle $90D98A.
constexpr std::uint16_t kLaunchBoy = 0x02, kLaunchStraight = 0x04, kLaunchAimed = 0x18;
constexpr std::uint16_t kFlightLob = 0x0E, kFlightAnyLevel = 0x12, kFlightBolt = 0x14, kFlightOwnerLevel = 0x1A;
constexpr std::uint16_t kHitBox = 0x10;  // $90DEF8: 16 x 16
constexpr std::uint16_t kAnyLevel = 0x40;

constexpr std::size_t kControlled = 0x0F44, kBoyAttack = 0x0A3F, kAttackKind = 0x0E9C, kShotPower = 0x0E9E;
constexpr std::size_t kForcedBoltPower = 0x23D1;  // $90DCF5: ersetzt einmal die Stärke des nächsten Blitzes

constexpr std::uint32_t kDirectionTable = 0x808B25;  // Anteil kleiner/großer Betrag * 64 -> Stufe (0 bis $20)
constexpr std::uint32_t kSineTable = 0x8088A3;       // 256 Richtungen, vorzeichenbehaftet, Betrag bis $100
constexpr std::uint32_t kBoltSegments = 0xC9060A;    // je 7 Byte: Metasprite (24 Bit), dx, dy
constexpr std::uint16_t kSegmentStop = 12;           // kürzer als 12 Pixel zum Ziel: fertig ($91CAAC)
constexpr std::uint8_t kBoltPriority = 0x30;         // $90DFF8: Attribut | $30
constexpr int kMaxSegments = 64;                     // Glieder je Blitz; jedes Glied kommt 14 bis 15 Pixel weit

constexpr std::size_t actor_at(ActorWord w) {
    return static_cast<std::size_t>(w);
}

std::uint16_t r16(Bytes wram, std::size_t a) {
    return peek_u16(wram, a);
}

// $90DC58: der nächste Platz im Ring, auch wenn er belegt ist.
std::uint16_t take_slot(evermore::span<std::uint8_t> wram) {
    std::uint16_t slot = r16(wram, kRing);
    if (slot < kFirst || slot >= kEnd || (slot - kFirst) % kSize != 0) slot = kFirst;  // kaputter Ring: nie daneben
    const std::uint16_t next = wrap16(slot + kSize);
    write_u16(wram, kRing, next < kEnd ? next : kFirst);
    return slot;
}

// $90819A: Animation des Geschosses nach der Blickrichtung des Besitzers.
void start_slot_animation(evermore::span<std::uint8_t> wram, const SpriteRom& rom, std::uint16_t slot,
                          std::uint16_t entry) {
    ActorBlock b;
    std::copy_n(wram.begin() + slot, kSize, b.bytes.begin());
    b.start_script(action_script(rom, facing_entry(rom, entry, r16(wram, slot + kFacing))));
    std::copy_n(b.bytes.begin(), kSize, wram.begin() + slot);
}

// $90DDD5-$90DDCA (Sprungtabelle $90DDAB): gerade in Blickrichtung, schräg mit dem vollen Tempo je Achse.
Velocity straight_velocity(std::uint16_t facing, std::uint16_t speed) {
    const std::uint16_t back = wrap16(-static_cast<int>(speed));
    const bool left = facing >= 0x0A, right = facing >= 0x02 && facing <= 0x06;
    const bool up = facing == 0x00 || facing == 0x02 || facing == 0x0E, down = facing >= 0x06 && facing <= 0x0A;
    Velocity v;
    v.x = right ? speed : left ? back : 0;
    v.y = down ? speed : up ? back : 0;
    return v;
}

// $90DE34: auf die gesteuerte Figur gezielt.
Velocity target_velocity(Bytes wram, const SpriteRom& rom, std::uint16_t slot, std::uint16_t speed) {
    const std::uint16_t target = r16(wram, kControlled);
    const auto dx = static_cast<std::int16_t>(r16(wram, target + actor_at(ActorWord::X)) - r16(wram, slot + kX));
    const auto dy = static_cast<std::int16_t>(r16(wram, target + actor_at(ActorWord::Y)) - r16(wram, slot + kY));
    std::uint16_t adx = 0, ady = 0;
    return aimed_velocity(rom, aim_direction(rom, dx, dy, adx, ady), speed);
}

// $90DD84: Lage in Sechzehntel, Geschwindigkeit nach der Art des Satzes.
void aim_slot(evermore::span<std::uint8_t> wram, const SpriteRom& rom, std::uint16_t slot,
              const combat::ProjectileSpec& spec) {
    if (spec.launch == kLaunchBoy) write_u16(wram, slot + kPower, r16(wram, kBoyAttack));  // $90DD7B
    const Velocity v = spec.launch == kLaunchAimed ? target_velocity(wram, rom, slot, spec.speed)
                                                   : straight_velocity(r16(wram, slot + kFacing), spec.speed);
    write_u16(wram, slot + kX, wrap16(r16(wram, slot + kX) << 4));
    write_u16(wram, slot + kY, wrap16(r16(wram, slot + kY) << 4));
    write_u16(wram, slot + kRise, spec.rise);
    write_u16(wram, slot + kVx, v.x);
    write_u16(wram, slot + kVy, v.y);
}

// $9080D2 auf dem Animationsblock des Platzes. Die Skripte der Geschosse setzen nur ihr Bild.
void animate_slot(evermore::span<std::uint8_t> wram, const SpriteRom& rom, std::uint16_t slot,
                  std::string& unsupported) {
    ActorBlock b;
    std::copy_n(wram.begin() + slot, kSize, b.bytes.begin());
    const AnimTick t = anim_tick(rom, b, slot);
    if (!t.complete || !t.outside.empty()) unsupported = "Animation eines Geschosses ($90DEB4)";
    std::copy_n(b.bytes.begin(), kSize, wram.begin() + slot);
}

bool flies_as_projectile(std::uint16_t flight) {
    return flight == kFlightLob || flight == kFlightAnyLevel || flight == kFlightOwnerLevel;
}

// Bild und Ende des Flugs: gerade Geschosse zählen Restbilder herunter ($90DEAF), geworfene fallen ($90DEBF: Steigen
// +$24 nimmt je Takt um eins ab, am Boden sind sie weg). false: der Platz ist frei.
bool still_flying(evermore::span<std::uint8_t> wram, const SpriteRom& rom, std::uint16_t slot, EffectTick& out) {
    if (r16(wram, slot + kFlight) != kFlightLob) {
        const std::uint16_t life = wrap16(r16(wram, slot + kLife) - 1);
        write_u16(wram, slot + kLife, life);
        if (negative16(life)) return false;
        animate_slot(wram, rom, slot, out.unsupported);
        return true;
    }
    animate_slot(wram, rom, slot, out.unsupported);
    const std::uint16_t rise = wrap16(r16(wram, slot + kRise) - 1);
    write_u16(wram, slot + kRise, rise);
    const std::uint16_t height = wrap16(rise + r16(wram, slot + kHeight));
    if (negative16(height)) return false;
    write_u16(wram, slot + kHeight, height);
    return true;
}

// $90DEA3-$90DF11: Flug, Schritt und Treffertest.
void tick_projectile(evermore::span<std::uint8_t> wram, const SpriteRom& rom, Fight& fight, std::uint16_t slot,
                     EffectTick& out) {
    const std::uint16_t owner = r16(wram, slot + kOwner);
    const std::uint16_t level =
        r16(wram, slot + kFlight) == kFlightOwnerLevel ? r16(wram, owner + actor_at(ActorWord::Level)) : kAnyLevel;
    if (!still_flying(wram, rom, slot, out)) return write_u16(wram, slot + kOwner, 0);  // $90DE9E
    const std::uint16_t x = wrap16(r16(wram, slot + kVx) + r16(wram, slot + kX));
    const std::uint16_t y = wrap16(r16(wram, slot + kVy) + r16(wram, slot + kY));
    write_u16(wram, slot + kX, x);
    write_u16(wram, slot + kY, y);
    Blow blow;
    blow.attacker = owner;
    blow.area.x = x >> 4;
    blow.area.y = y >> 4;
    blow.area.width = blow.area.height = kHitBox;
    blow.area.level = level;
    blow.area.z = r16(wram, slot + kHeight);
    blow.kind = r16(wram, slot + kKind);
    blow.power = r16(wram, slot + kPower);
    write_u16(wram, kShotPower, blow.power);
    write_u16(wram, kAttackKind, blow.kind);
    ActorBlock attacker;
    std::copy_n(wram.begin() + owner, ActorBlock::kSize, attacker.bytes.begin());
    const ActorBlock before = attacker;
    if (fight.resolve(blow, attacker)) write_u16(wram, slot + kOwner, 0);  // $8FB6A6: verbraucht
    for (std::size_t i = 0; i < ActorBlock::kSize; ++i)
        if (attacker.bytes[i] != before.bytes[i]) wram[owner + i] = attacker.bytes[i];
}

// $90DFCC/$91CA79: Lebensdauer herunter, dann die Glieder vom Start zum Ziel in Bildschirmpixeln.
void tick_bolt(evermore::span<std::uint8_t> wram, const SpriteRom& rom, std::uint16_t slot, EffectTick& out) {
    const std::uint16_t life = wrap16(r16(wram, slot + kRise) - 1);
    write_u16(wram, slot + kRise, life);
    if (negative16(life)) return write_u16(wram, slot + kOwner, 0);
    const std::uint16_t cam_x = r16(wram, script::kScrollX), cam_y = r16(wram, script::kScrollY);
    std::uint16_t x = wrap16(r16(wram, slot + kX) - cam_x), y = wrap16(r16(wram, slot + kY) - cam_y);
    const std::uint16_t tx = wrap16(r16(wram, slot + kVx) - cam_x), ty = wrap16(r16(wram, slot + kVy) - cam_y);
    const auto attr = static_cast<std::uint8_t>(r16(wram, slot + kAttributes) | kBoltPriority);
    // $91CA83: Glied berechnen ($91CA90), zeichnen ($809032), bis das Ziel nah ist. Das Original hat keine Grenze;
    // hier meldet der Takt einen Blitz, der nicht ankommt (falsche Daten), statt ohne Ende Glieder anzuhängen.
    for (int n = 0;; ++n) {
        std::uint16_t adx = 0, ady = 0;
        const std::uint16_t dir =
            aim_direction(rom, static_cast<std::int16_t>(tx - x), static_cast<std::int16_t>(ty - y), adx, ady);
        if (std::max(adx, ady) < kSegmentStop) return;
        if (n == kMaxSegments) {
            write_u16(wram, slot + kOwner, 0);
            out.error = "Blitz ohne Ende ($91CA83)";
            return;
        }
        // $91CAB3: Zufall mit gesetztem Übertrag; (r & $7F) >> 1 - $20 - Leihe, + Richtung + Übertrag, auf
        // Achtel gerundet.
        bool carry = true;
        const std::uint16_t r = script::random_step(wram, carry);
        const unsigned half = (r & 0x7Fu) >> 1, low = r & 1u;
        const int diff = static_cast<int>(half) - 0x20 - static_cast<int>(1 - low);
        const unsigned no_borrow = diff >= 0 ? 1u : 0u;
        const unsigned step = ((static_cast<unsigned>(diff) & 0xFFFFu) + dir + no_borrow) & 0xF8u;
        const std::uint32_t entry = kBoltSegments + step - (step >> 3);  // 7 Byte je Achtelschritt
        SpriteDraw d;
        d.x = x;
        d.y = y;
        d.attr = attr;
        d.metasprite = rom.word(entry) | static_cast<std::uint32_t>(rom.byte(entry + 2)) << 16;
        out.draws.push_back(d);
        x = wrap16(x + rom.word(entry + 3));
        y = wrap16(y + rom.word(entry + 5));
    }
}

// $80AEDA: der kleinere Betrag mal 64 durch den größeren (nur die unteren Bytes, wie die Divisionseinheit sie
// bekommt), das Ergebnis indiziert die Tabelle; durch 0 liefert die Einheit $FFFF.
std::uint16_t direction_step(const SpriteRom& rom, std::uint16_t small, std::uint16_t big) {
    const auto dividend = static_cast<std::uint16_t>((small & 0xFF) << 6);
    const std::uint8_t divisor = static_cast<std::uint8_t>(big);
    const std::uint32_t q = divisor ? dividend / divisor : 0xFFFFu;
    return rom.byte(kDirectionTable + q);
}

// $80B02E-$80B06A: Betrag mal Sinus über die Multiplikationseinheit; ungerades Tempo rechnet $80B0B5 genauer.
std::uint16_t scaled_by_sine(std::uint16_t sine, std::uint16_t speed) {
    const bool negative = negative16(sine);
    const std::uint16_t value = negative ? wrap16(-static_cast<int>(sine)) : sine;
    const unsigned product = ((value >> 1) & 0xFFu) * (speed & 0xFFu);
    std::uint16_t result = wrap16(static_cast<int>(negative ? 0u - product : product) << 1);
    if (speed & 1) result = wrap16(negative ? result - speed : result + speed);
    const auto high = static_cast<std::uint16_t>(result >> 8);
    return negative ? static_cast<std::uint16_t>(high | 0xFF00) : high;
}

}  // namespace

void clear_effect_list(evermore::span<std::uint8_t> wram) {
    write_u16(wram, kRing, kFirst);
    for (std::uint16_t slot = kFirst; slot < kEnd; slot = wrap16(slot + kSize)) write_u16(wram, slot + kOwner, 0);
}

void launch_projectile(evermore::span<std::uint8_t> wram, const SpriteRom& rom, const combat::CombatRom& tables,
                       const Fight& fight, std::uint16_t owner, const ActorBlock& block, const AnimLaunch& shot,
                       std::string& unsupported) {
    const combat::ProjectileSpec spec = tables.projectile(shot.record);
    const bool known = (spec.launch == kLaunchBoy || spec.launch == kLaunchStraight || spec.launch == kLaunchAimed) &&
                       flies_as_projectile(spec.flight) && spec.palette == 0;
    if (!known) {
        unsupported = evermore::format("Effektsatz $90:{:04X} ($90DCC7)", shot.record);
        return;
    }
    const std::uint16_t slot = take_slot(wram);
    write_u16(wram, slot + kOwner, owner);
    write_u16(wram, slot + kFacing, block.get(ActorWord::Facing));
    write_u16(wram, slot + kAttributes, block.get(ActorWord::Attributes));
    write_u16(wram, slot + kX, wrap16(block.get(ActorWord::X) + shot.dx));
    write_u16(wram, slot + kY, wrap16(block.get(ActorWord::Y) + shot.dy));
    write_u16(wram, slot + kHeight, wrap16(shot.dz * 16 + block.get(ActorWord::Height)));
    write_u16(wram, slot + kPower, spec.power ? spec.power : fight.power(owner, block));
    write_u16(wram, slot + kKind, spec.attack);
    if (spec.action) start_slot_animation(wram, rom, slot, spec.action);
    write_u16(wram, slot + kLife, spec.life);
    write_u16(wram, slot + kFlight, spec.flight);
    aim_slot(wram, rom, slot, spec);
}

void add_bolt(evermore::span<std::uint8_t> wram, const BoltLaunch& bolt, const Fight& fight) {
    ActorBlock owner;
    std::copy_n(wram.begin() + bolt.owner, ActorBlock::kSize, owner.bytes.begin());
    std::uint16_t power = bolt.power ? bolt.power : fight.power(bolt.owner, owner);
    if (const std::uint16_t forced = r16(wram, kForcedBoltPower)) {
        power = forced;
        write_u16(wram, kForcedBoltPower, 0);
    }
    const std::uint16_t slot = take_slot(wram);
    write_u16(wram, slot + kOwner, bolt.owner);
    write_u16(wram, slot + kFacing, owner.get(ActorWord::Facing));
    write_u16(wram, slot + kPower, power);
    write_u16(wram, slot + kKind, bolt.kind);
    write_u16(wram, slot + kAttributes, bolt.attributes);
    write_u16(wram, slot + kX, bolt.x);
    write_u16(wram, slot + kY, bolt.y);
    write_u16(wram, slot + kHeight, bolt.height);
    write_u16(wram, slot + kVx, bolt.target_x);
    write_u16(wram, slot + kVy, bolt.target_y);
    write_u16(wram, slot + kRise, bolt.life);
    write_u16(wram, slot + kFlight, kFlightBolt);  // $90DD49
}

void tick_effects(evermore::span<std::uint8_t> wram, const SpriteRom& rom, Fight& fight, EffectTick& out) {
    for (std::uint16_t slot = kFirst; slot < kEnd; slot = wrap16(slot + kSize)) {
        if (r16(wram, slot + kOwner) == 0) continue;
        const std::uint16_t flight = r16(wram, slot + kFlight);
        if (flight == kFlightBolt)
            tick_bolt(wram, rom, slot, out);
        else if (flies_as_projectile(flight))
            tick_projectile(wram, rom, fight, slot, out);
        else
            out.unsupported = evermore::format("Effekt mit Taktart ${:02X} ($90DE81)", flight);
    }
}

std::vector<ShotSprite> projectile_sprites(Bytes wram) {
    std::vector<ShotSprite> out;
    for (std::uint16_t slot = kFirst; slot < kEnd; slot = wrap16(slot + kSize)) {
        // $90DBCB: belegt und mit Bild (Mitte und Bank des Zeigers).
        if (r16(wram, slot + kOwner) == 0 || r16(wram, slot + kBody + 1) == 0) continue;
        ShotSprite s;
        s.x = r16(wram, slot + kX) >> 4;
        s.y = r16(wram, slot + kY) >> 4;
        s.shown_y = wrap16(r16(wram, slot + kY) - r16(wram, slot + kHeight)) >> 4;
        s.level = static_cast<std::uint8_t>((r16(wram, slot + kLevel) & 0x30) >> 4);
        s.sprite = peek_u24(wram, slot + kBody);
        s.attributes = r16(wram, slot + kAttributes);
        out.push_back(s);
    }
    return out;
}

std::uint16_t aim_direction(const SpriteRom& rom, std::int16_t dx, std::int16_t dy, std::uint16_t& adx,
                            std::uint16_t& ady) {
    // Acht Oktanten wie $80AEAB; der Vergleich der Beträge ist ein 16-Bit-CMP mit Blick auf das Vorzeichenbit.
    const auto below = [](std::uint16_t a, std::uint16_t b) { return static_cast<std::int16_t>(a - b) < 0; };
    adx = static_cast<std::uint16_t>(dx >= 0 ? dx : -dx);
    ady = static_cast<std::uint16_t>(dy >= 0 ? dy : -dy);
    std::uint16_t t = 0;
    if (dx >= 0 && dy >= 0) {
        if (below(ady, adx)) return direction_step(rom, ady, adx);
        t = direction_step(rom, adx, ady);
        return static_cast<std::uint16_t>(0x40 - t);
    }
    if (dx >= 0) {
        if (below(ady, adx)) return static_cast<std::uint16_t>(-direction_step(rom, ady, adx));
        return static_cast<std::uint16_t>(direction_step(rom, adx, ady) - 0x40);
    }
    if (dy >= 0) {
        if (below(ady, adx)) return static_cast<std::uint16_t>(0x80 - direction_step(rom, ady, adx));
        return static_cast<std::uint16_t>(direction_step(rom, adx, ady) + 0x40);
    }
    if (below(ady, adx)) return static_cast<std::uint16_t>(direction_step(rom, ady, adx) - 0x80);
    return static_cast<std::uint16_t>(-0x40 - direction_step(rom, adx, ady));
}

Velocity aimed_velocity(const SpriteRom& rom, std::uint16_t direction, std::uint16_t speed) {
    const auto index = static_cast<std::uint32_t>((direction & 0xFF) * 2);
    Velocity v;
    v.y = scaled_by_sine(rom.word(kSineTable + index), speed);
    v.x = scaled_by_sine(rom.word(kSineTable + ((index + 0x80) & 0x1FF)), speed);
    return v;
}

}  // namespace evermore

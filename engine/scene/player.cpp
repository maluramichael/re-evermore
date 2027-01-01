#include "scene/player.h"

#include <algorithm>
#include <array>
#include "core/format.h"

#include "core/bytes.h"
#include "scene/figure_ram.h"
#include "scene/steering.h"
#include "script/vm.h"

namespace evermore {
namespace {

constexpr std::size_t kWramSize = 0x20000;

// WRAM des Spiels (Bank $7E, Versatz im Abbild).
using figure_ram::in_chain, figure_ram::kMaxActors;
constexpr std::size_t kWramChainHead = figure_ram::kChainHead, kWramControlled = script::kPlayer, kWramPhase = 0x0F38;
constexpr std::size_t kWramPadLatch = 0x0104, kWramPadHeld = 0x0EC8;
constexpr std::size_t kWramRunButton = script::kRunButton, kWramAttackButton = script::kAttackButton,
                      kWramRunFlags = 0x2262;
constexpr std::size_t kWramAttackLock = 0x23BF, kWramChargeMax = 0x0A52, kWramChargeRate = 0x0A54;
constexpr std::size_t kWramDogChargeRate = 0x0A9E, kWramBoyLevelTable = 0x0B0B, kWramDogLevelTable = 0x0B0F;
constexpr std::size_t kWramDogPresent = 0x4F61;
constexpr std::size_t kWramIdleA = 0x1462, kWramIdleB = 0x1464, kWramIdleTimer = 0x1466, kWramIdlePick = 0x1468;
constexpr std::size_t kWramBounds = script::kMoveBounds;
constexpr std::size_t kWramStepCount = script::kStepTriggerBytes, kWramStepList = script::kStepTriggerList;
constexpr std::size_t kWramButtonCount = script::kButtonTriggerBytes, kWramButtonList = script::kButtonTriggerList;
constexpr std::size_t kWramTriggerDx = script::kTriggerOffsetX, kWramTriggerDy = script::kTriggerOffsetY;
constexpr std::size_t kWramLastStep = 0x2429, kWramTriggerX = 0x2421;
constexpr std::size_t kWramCamTarget = 0x00BF, kWramCamFrac = 0x0F3A, kWramCamNear = script::kCamNear,
                      kWramCamWindow = 0x23E9;
constexpr std::size_t kWramViewMax = 0x08F6, kWramCamSpeed = 0x242F, kWramCamForced = 0x242B;
constexpr std::size_t kWramCamLock = 0x0F86, kWramCamLockY = 0x0617, kWramShake = 0x00C5;
constexpr std::size_t kWramSecondTarget = 0x143C, kWramView = 0x0059;
constexpr std::size_t kWramPrioFlag = 0x23C1, kWramHighThreshold = 0x23C5, kWramScrollMode = 0x241F;
constexpr std::size_t kWramBg1 = 0x010E, kWramHudFlags = 0x0B29, kWramPartyFlags = 0x2261;

constexpr std::uint16_t kBoy = script::kBoyEntity, kDog = script::kDogEntity;
constexpr std::uint32_t kRomStats = 0x8E0000;            // +$60 zeigt in Bank $8E: unter $2000 WRAM, sonst ROM
constexpr std::uint32_t kPartnerChargeTable = 0x8FDD5D;  // $8FCC26: Ladegrenzen je Stufe
constexpr std::size_t kRamRecords = 0x2000;

// Character block (+$60): type (jump table $8FCB75), radius, charge rate, script entries.
constexpr int kRecType = 0x03, kRecRadius = 0x0D, kRecCharge = 0x2E, kRecStand = 0x32, kRecWalk = 0x34, kRecRun = 0x36;
constexpr std::uint16_t kTypeStanding = 2;  // $8FD714: only stands ($90828E)
constexpr std::uint16_t kTypePlayer = 4;    // $8FCFF3: the boy, controlled via $8FCD1D
constexpr std::uint16_t kTypeDog = 6;       // $8FD03D: the dog, as a companion following his trail

// Bits des Figurenblocks.
constexpr std::uint16_t kStateSkip = 0x1000, kStateFrozen = 0x0001, kStateWake = 0x2000, kStateHeld = 0x0800;
constexpr std::uint16_t kStateNoControl = 0x0040, kStateStand = 0x0021;
constexpr std::uint16_t kFlagsClear = 0xFFF8, kFlagsNoStep = 0x1000, kFlagsCharging = 0x0800;
constexpr std::uint16_t kFlags14Attack = 0xF000, kFlags14Clear = 0xFBFF, kFlags14AltPad = 0xC000;
constexpr std::uint16_t kFlags14Run = 0x0800;  // $8FCCD2: gelenkte Figur rennt
constexpr std::uint16_t kSpeedNoCharge = 0x0018, kSpeedPartner = 0x0010, kSpeedRunning = 0x0008;
constexpr std::uint16_t kSpeedDash = 0xC000;
constexpr std::uint16_t kChargeFull = 0x0400;
constexpr std::size_t kWramChargeTimer = 0x0B47;
constexpr std::uint16_t kChargeFlash = 15;
constexpr std::uint16_t kStrikeable = 0x0900;  // bits 8-11 = 9: B attacks after the trigger
constexpr std::uint16_t kTalkable = 0x0040;    // +$68
constexpr int kStepMax = 5;                    // $8FCBD3
constexpr int kTalkReach = 0x21, kTriggerReach = 16;
constexpr int kHeightReach = 0x230;
constexpr std::uint16_t kRunAllowed = 0x0002;
constexpr std::uint16_t kRingBoy = 0x4000, kRingDog = 0x0040, kDogBusy = 0x1021;
constexpr std::uint16_t kIdleBase = 0x04B0, kIdleMask = 0x07FF;

constexpr std::size_t at(ActorWord w) {
    return static_cast<std::size_t>(w);
}
std::uint16_t w(Bytes wram, std::size_t a) {
    return read_u16(wram, a);
}
MoverKind kind_of(std::uint16_t address) {
    if (address < kBoy) return MoverKind::Monster;
    return address == kDog ? MoverKind::Dog : MoverKind::Boy;
}

constexpr char kChainBroken[] = "Figurenkette $7E3DDF ohne Ende (über 256 Figuren)";

}  // namespace

FieldActors::FieldActors(evermore::span<const std::uint8_t> rom)
    : rom_(rom), tables_(read_movement_tables(rom)), paths_(read_path_tables(rom)) {
    if (combat::CombatRom::covers(rom)) combat_.emplace(rom);
}

PathContext FieldActors::path_context() const {
    return {*grid_, tables_, paths_};
}

PathContext FieldActors::path_context(const CollisionGrid& grid) const {
    return {grid, tables_, paths_};
}

std::uint16_t FieldActors::r16(std::size_t a) const {
    return read_u16(wram_, a);
}

void FieldActors::w16(std::size_t a, std::uint16_t v) {
    write_u16(wram_, a, v);
}

ActorBlock FieldActors::load(std::uint16_t address) const {
    // A 16-bit address plus $AE always fits in the image (attach checks for 128 KB).
    ActorBlock b;
    std::copy_n(wram_.begin() + address, ActorBlock::kSize, b.bytes.begin());
    return b;
}

// Write back only what the turn changed: an NPC block is $8E bytes, the working copy $AE;
// this avoids overwriting the start of the next block with old data, while writes past the end (as in the
// original, into the next block) are preserved.
void FieldActors::store(std::uint16_t address, const ActorBlock& before, const ActorBlock& after) {
    for (std::size_t i = 0; i < ActorBlock::kSize; ++i)
        if (after.bytes[i] != before.bytes[i]) wram_[address + i] = after.bytes[i];
}

std::uint16_t FieldActors::record(std::uint16_t stats, int offset) const {
    const int a = stats + offset;
    if (a + 1 < static_cast<int>(kRamRecords)) return r16(static_cast<std::size_t>(a));
    return rom_.word(kRomStats | static_cast<std::uint16_t>(a));
}

std::uint16_t FieldActors::partner_charge_limit(std::uint16_t address) const {
    return rom_.word(kPartnerChargeTable + r16(address == kDog ? kWramDogLevelTable : kWramBoyLevelTable));
}

std::uint16_t FieldActors::rng(bool carry_in, bool& carry_out) {
    carry_out = carry_in;
    return script::random_step(wram_, carry_out);  // $80859B
}

bool FieldActors::attach(evermore::span<std::uint8_t> wram, const CollisionGrid& grid) {
    if (!error_.empty()) return false;  // stopped like a VM after an error
    if (wram.size() < kWramSize) {
        error_ = "WRAM-Abbild kürzer als 128 KB";
        return false;
    }
    events_.clear();
    reported_ = 0;
    palette_requests_.clear();
    wram_ = wram;
    grid_ = &grid;
    pad_.restore(r16(kWramPadHeld), r16(kWramPadLatch));
    return true;
}

void FieldActors::note(std::string where) {
    ++unsupported_;
    if (std::find(gaps_.begin(), gaps_.end(), where) == gaps_.end()) gaps_.push_back(where);
    last_unsupported_ = std::move(where);
}

std::uint16_t FieldActors::random(bool carry) {
    bool out = false;
    return rng(carry, out);
}

evermore::span<std::uint8_t> FieldActors::segment_slot(std::uint16_t address) {
    return segments::slot_at(wram_, address);
}

void FieldActors::pass(evermore::span<std::uint8_t> wram, const CollisionGrid& grid) {
    if (!attach(wram, grid)) return;
    run_chain();
    grid_ = nullptr;
    wram_ = {};
}

void FieldActors::animate(evermore::span<std::uint8_t> wram, const CollisionGrid& grid, std::uint16_t address) {
    if (!attach(wram, grid)) return;
    current_ = address;
    player_movement_ = false;
    ActorBlock b = load(address);
    const ActorBlock before = b;
    const AnimTick t = anim_tick(rom_, b, address, this);
    const bool taken = t.complete && t.outside.empty();
    finish_effects(taken, b);
    if (!taken) {
        note("Animation ohne Nachbau ($9080D2 außerhalb des Durchlaufs)");
    } else {
        store(address, before, b);
        request_palettes(address, t);
        wake(t);
    }
    grid_ = nullptr;
    wram_ = {};
}

void FieldActors::tick(evermore::span<std::uint8_t> wram, std::uint16_t held, const CollisionGrid& grid) {
    figures(wram, held, grid);
    if (!error_.empty()) return;
    if (!palette_requests_.empty()) note("Effektpalette $4B ($90CD7F) in der Kartenszene");
    camera(wram);
}

void FieldActors::figures(evermore::span<std::uint8_t> wram, std::uint16_t held, const CollisionGrid& grid) {
    if (!attach(wram, grid)) return;
    pad_.update(held);  // NMI ($80847A)
    run_chain();
    if (!error_.empty()) {
        grid_ = nullptr;
        wram_ = {};
        return;
    }
    if (walk_through_walls_) catch_up_dog();
    const std::uint16_t controlled = r16(kWramControlled);
    if (controlled != 0 && in_chain(wram_, controlled)) {  // $8FB01E
        const ActorBlock p = load(controlled);
        if (!(p.get(ActorWord::State) & kStateStand)) {
            if (p.get(ActorWord::CellAttr) & kAttrStep) {
                step_trigger(p);
            } else {
                w16(kWramLastStep, 0xFFFF);
            }
        }
    }
    report_events();
    w16(kWramPadHeld, pad_.held());
    w16(kWramPadLatch, pad_.latched());
    grid_ = nullptr;
    wram_ = {};
}

// $8FAF5F: frame tick, then each character in the chain takes its turn on a working block.
void FieldActors::run_chain() {
    wram_[kWramPhase] = next_phase(tables_, wram_[kWramPhase]);
    const auto turn = [this](std::uint16_t address, ActorBlock& b) {
        prelude(b);
        const std::uint16_t state = b.get(ActorWord::State);
        if (state & kStateSkip) return;
        hit_reactions(address, b);
        const std::uint16_t now = b.get(ActorWord::State);
        if (now & (kStateWake | kStateFrozen)) {
            if (now & kStateFrozen) return;
            b.set(ActorWord::State, wrap16((now | kStateFrozen) & ~kStateWake));
        }
        control(address, b);
        pending_moved_.clear();
        const AnimTick t = anim_tick(rom_, b, address, this);
        finish_animation(address, b, t);
        pending_moved_.clear();
    };
    std::size_t n = 0;
    for (std::uint16_t e = r16(kWramChainHead), next = 0; e != 0; e = next) {
        if (++n > kMaxActors) {
            error_ = kChainBroken;
            return;
        }
        current_ = e;
        player_movement_ = false;
        ActorBlock b = load(e);
        const ActorBlock before = b;
        turn(e, b);
        store(e, before, b);
        next = r16(e + at(ActorWord::Next));  // an event can take the figure out of the chain
        report_events();
    }
}

void FieldActors::finish_animation(std::uint16_t address, ActorBlock& b, const AnimTick& t) {
    if (!t.complete) {
        note(evermore::format("Animation nicht nachgebaut (Opcode ${:02X})", t.stopped_at));
        finish_effects(t.complete, b);
        if (address == r16(kWramControlled) && b.get(ActorWord::Hp) != 0 &&
            (b.get(ActorWord::State) & kStateNoControl)) {
            // The discarded tick cannot reach its normal release. Cancel the action and its pending charge.
            b.set(ActorWord::State, wrap16(b.get(ActorWord::State) & ~kStateNoControl));
            b.set(ActorWord::Flags, wrap16(b.get(ActorWord::Flags) & ~kFlagsCharging));
            if (const auto slot = b.get(ActorWord::ScriptCall)) {
                script::wake_slot(wram_, slot, b.get(ActorWord::ScriptArg));
                b.set(ActorWord::ScriptCall, 0);
                b.set(ActorWord::ScriptArg, 0);
            }
            stand(b);
        }
        return;
    }
    // $4B (effect palette) becomes a request to the caller (palette_requests); other unimplemented effects count as
    // gaps.
    std::string outside = t.outside;
    for (std::size_t p = outside.find("4B "); p != std::string::npos; p = outside.find("4B ")) outside.erase(p, 3);
    if (!outside.empty()) note("Animation mit fremder Wirkung: " + outside);
    finish_effects(t.complete, b);
    request_palettes(address, t);
    wake(t);
    // Advance control blocks ($8FA784) only when the tick is fully accepted: a discarded tick must not affect
    // other characters' control blocks. The original does this just after the step, during the tick.
    for (const std::uint16_t control : pending_moved_) steering_->moved(*this, address, b, control);
}

void FieldActors::report_events() {
    while (happened_ && reported_ < events_.size()) happened_(FieldEvent(events_[reported_++]));
}

void FieldActors::request_palettes(std::uint16_t address, const AnimTick& t) {
    if (t.palette_request) palette_requests_.push_back({address, t.palette_request, -1});
    if (t.row_palette) palette_requests_.push_back({address, t.row_palette, 3});
    if (t.row2_palette) palette_requests_.push_back({address, t.row2_palette, 2});
}

// $8CD3D9 from animation command $53: the slot waiting for the animation to end gets its bits.
void FieldActors::wake(const AnimTick& t) {
    if (t.wake_slot != 0) script::wake_slot(wram_, t.wake_slot, t.wake_bits);
}

// $8FAF96-$8FAFCD: cell word under the character, height ($1E with rising $20), timer $36/$38.
void FieldActors::prelude(ActorBlock& b) {
    b.set(ActorWord::CellAttr, grid_->attribute(b.get(ActorWord::Cell) / 2));
    const std::uint16_t h = wrap16(b.get(ActorWord::Height2) - 1 + b.get(ActorWord::Height));
    if (h == 0 || (h & 0x8000)) {
        b.set(ActorWord::Height2, 0);
        b.set(ActorWord::Height, 0);
    } else {
        b.set(ActorWord::Height, h);
        b.set(ActorWord::Height2, wrap16(b.get(ActorWord::Height2) - 1));
    }
    if (b.get(ActorWord::Timer) != 0) {
        const std::uint16_t t = wrap16(b.get(ActorWord::Timer2) - 1);
        b.set(ActorWord::Timer2, t);
        if (t & 0x8000) {
            b.set(ActorWord::Timer, 0);
            b.set(ActorWord::Timer2, 0);
        }
    }
}

// $8FB23E from animation command $51: incoming carry is from the preceding CPY (1).
bool FieldActors::idle_timer() {
    bool carry = false;
    const std::uint16_t r = rng(true, carry);
    w16(kWramIdleTimer, wrap16((r & 0x07FF) + 0x04B0 + (carry ? 1 : 0)));
    return true;
}

// $8FCBB3: control of a character.
void FieldActors::control(std::uint16_t address, ActorBlock& b) {
    const std::uint16_t old_state = b.get(ActorWord::State);
    w16(figure_ram::kOldState, old_state);
    b.set(ActorWord::State, wrap16(old_state & ~kStateHeld));
    const std::uint16_t old_flags = b.get(ActorWord::Flags);
    w16(figure_ram::kOldFlags, old_flags);
    const std::uint16_t flags = wrap16(old_flags & kFlagsClear);
    b.set(ActorWord::Flags, flags);
    b.set(ActorWord::MaxStep, (flags & kFlagsNoStep) ? 0 : kStepMax);
    charge_up(address, b);
    const std::uint16_t controlled = r16(kWramControlled);
    if (address >= kBoy && address != controlled) charge_partner(address, b);
    if (old_state & kStateNoControl) return;
    b.set(ActorWord::Flags14, wrap16(b.get(ActorWord::Flags14) & kFlags14Clear));
    if (const std::uint16_t partner = b.get(ActorWord::Partner)) {
        if (!in_chain(wram_, partner) || !(r16(partner + at(ActorWord::Speed)) & kSpeedPartner))
            b.set(ActorWord::Partner, 0);
    }
    if (const std::uint16_t control = b.get(ActorWord::Attached2); !(control & 0x8000))
        return steer_by_block(address, b, control);
    if (b.get(ActorWord::State) & kStateStand) return stand(b);
    if (address < kBoy && (b.get(ActorWord::Flags14) & kFlags14Attack)) {  // $8FD284
        note("Angriff einer Nebenfigur ($8FD284)");
        return;
    }
    control_by_type(address, b, controlled);
}

void FieldActors::charge_up(std::uint16_t address, ActorBlock& b) {
    if (b.get(ActorWord::Hp) == 0) {
        b.set(ActorWord::Charge, 0);
        return;
    }
    if (b.get(ActorWord::Speed) & kSpeedNoCharge) return;
    const std::uint16_t charge = b.get(ActorWord::Charge);
    if (!cmp_negative(charge, kChargeFull)) return;
    const std::uint16_t c = wrap16(charge + record(b.get(ActorWord::Stats), kRecCharge));
    // $8FCC00: when the controlled character reaches full charge, flash and sound start (scene/charge_glow).
    if (!cmp_negative(c, kChargeFull) && address == r16(kWramControlled)) w16(kWramChargeTimer, kChargeFlash);
    b.set(ActorWord::Charge, cmp_negative(c, kChargeFull) ? c : kChargeFull);
}

// $8FCCCA: the character follows its control block at +$6C.
void FieldActors::steer_by_block(std::uint16_t address, ActorBlock& b, std::uint16_t control) {
    if (!steering_) {
        note("Steuerblock +$6C ohne Steuerer ($8FCCCA)");
        return;
    }
    steering_->steer(*this, address, b, control);
    if (b.get(ActorWord::Flags14) & kFlags14Run) return run_script(b);
    walk(b);
}

void FieldActors::control_by_type(std::uint16_t address, ActorBlock& b, std::uint16_t controlled) {
    // $8FCFF3: controlled by buttons; the dog as player character ($8FCE61) and all other jump table targets
    // $8FCB75 are unimplemented.
    const auto type = static_cast<std::uint8_t>(record(b.get(ActorWord::Stats), kRecType));
    const bool figure = type == kEnemyWalker || type == kEnemyRooted || type == kEnemyFlyer ||
                        type == kEnemyCommanded || type == kEnemyTarSkull;
    if (figure && address < kBoy && steering_) return steering_->enemy(*this, address, b, type, rom_.byte(b.script()));
    if (type == kTypeStanding) return stand(b);
    if (type == kTypePlayer && address == controlled && address == kBoy) {
        player_movement_ = true;
        return player_input(b);
    }
    if (type == kTypeDog && address != controlled && steering_)
        return steering_->partner(*this, address, b, b.get(ActorWord::Attached3));
    note("Steuerung nach Typ ($8FCB75) " + std::to_string(type));
}

// $8FCC16-$8FCC66: the uncontrolled partner (boy or dog, the current character) charges up to its level limit.
void FieldActors::charge_partner(std::uint16_t address, ActorBlock& b) {
    const std::uint16_t charge = b.get(ActorWord::Charge);
    if (cmp_negative(charge, kChargeFull)) return;
    const std::uint16_t limit = partner_charge_limit(address);
    if (!cmp_negative(charge, limit)) return;
    const std::uint16_t rate = r16(address == kDog ? kWramDogChargeRate : kWramChargeRate);
    const std::uint16_t c = wrap16(charge + rate - 3);
    b.set(ActorWord::Charge, cmp_negative(c, limit) ? c : limit);
}

// $8FCD1D: Spielerfigur nach den Tasten.
void FieldActors::player_input(ActorBlock& b) {
    bool carry = false;
    saved_idle_ = r16(kWramIdleTimer);
    const std::uint16_t r = rng(true, carry);  // carry from CPY $0F44 (set)
    w16(kWramIdleTimer, wrap16((r & kIdleMask) + kIdleBase + (carry ? 1 : 0)));
    // The C flag carries from here to the idle animation randomizer ($8FCE40). $8FB245 ADC #$04B0 never overflows.
    idle_carry_ = false;
    const std::uint16_t held = pad_.held();
    const std::uint16_t attack_button = r16(kWramAttackButton);
    if ((r16(figure_ram::kOldFlags) & kFlagsCharging) && (attack_button & held)) keep_charging(b);
    if (const int pad = (pad_.latched() >> 8) & 0xF) {
        const bool alt = (b.get(ActorWord::Flags14) & kFlags14AltPad) != 0;
        b.set(ActorWord::Facing,
              (alt ? tables_.facing_of_pad_alt : tables_.facing_of_pad)[static_cast<std::size_t>(pad)]);
    }
    if (pad_.take(kRingBoy)) events_.push_back({FieldEvent::Kind::Ring, kBoy, kBoy});
    const bool dog_busy = in_chain(wram_, kDog) && (r16(kDog + at(ActorWord::State)) & kDogBusy);
    if (!dog_busy && pad_.take(kRingDog)) events_.push_back({FieldEvent::Kind::Ring, kDog, kDog});
    if (pad_.take(attack_button)) {
        switch (press_b(b)) {
            case BPress::Idle:
                return idle(b);
            case BPress::Done:
                return;
            case BPress::Direction:
                return directions(b);
            case BPress::Continue:
                break;
        }
    }
    if ((r16(figure_ram::kOldFlags) & kFlagsCharging) && !(held & attack_button)) return release_charge(b);
    directions(b);
}

// The attack button stays held while charging.
void FieldActors::keep_charging(ActorBlock& b) {
    const std::uint16_t charge = b.get(ActorWord::Charge);
    if (!cmp_negative(charge, kChargeFull)) {
        std::uint16_t c = wrap16(charge + r16(kWramChargeRate) - 3);
        const std::uint16_t max = r16(kWramChargeMax);
        idle_carry_ = c >= max;  // $8FCD46 CMP $0A52
        if (idle_carry_) c = max;
        b.set(ActorWord::Charge, c);
    } else {
        idle_carry_ = charge >= kChargeFull;  // $8FCD39 CMP #$0400
    }
}

// The attack button let go while charging.
void FieldActors::release_charge(ActorBlock& b) {
    idle_carry_ = b.get(ActorWord::Charge) >= kChargeFull + 1;  // $8FCDFE CMP #$0401
    if (idle_carry_) {                                          // geladener Angriff $8FCE31
        if (r16(kWramAttackLock) != 0) return directions(b);
        return charge_attack(b);
    }
    b.set(ActorWord::Flags, wrap16(b.get(ActorWord::Flags) & ~kFlagsCharging));
    directions(b);
}

// $8FCE09: mit Richtung laufen (mit dem Laufknopf rennen), sonst Ruhe.
void FieldActors::directions(ActorBlock& b) {
    if (pad_.latched() & kPadDirections) {
        if (pad_.latched() & r16(kWramRunButton)) return run(b);
        return walk(b);
    }
    idle(b);
}

// B ($8FCDA2): talk to a character, otherwise check the cell in front (button trigger), otherwise attack ($8FCE31).
FieldActors::BPress FieldActors::press_b(ActorBlock& b) {
    if (!talk_search(b)) {
        idle_carry_ = false;  // $8FAC12 CLC
        return BPress::Idle;
    }
    const std::uint16_t pos = b.get(ActorWord::CellPos);
    int cell = ((pos >> 8) * (grid_->width & 0xFF) + (pos & 0xFF)) * 2;
    // Jump table $8FC338: adjacent cell for the facing direction; diagonal directions count as horizontal.
    const int facing = b.get(ActorWord::Facing);
    if (facing == 0) {
        cell -= grid_->width * 2;
    } else if (facing <= 6) {
        cell += 2;
    } else if (facing == 8) {
        cell += grid_->width * 2;
    } else {
        cell -= 2;
    }
    // C flag for jump targets: the cell table is in bank $7F; offset plus row stays below 64 KB.
    // Therefore it sets carry only when facing up ($8FC30E SEC, SBC $0F48), except in the top row.
    idle_carry_ = facing == 0 && cell >= 0;
    const std::uint16_t attr = grid_->attribute(cell / 2);
    if (attr & kAttrButton) {
        // $8FAC9E/$8FACFD: without a hit, carry stays set; script start ($8CD2FD) clears it.
        idle_carry_ = !button_trigger(b);
        if (((attr ^ kStrikeable) & kAttrCross) != 0) return BPress::Continue;
    }
    if (r16(kWramAttackLock) != 0) return BPress::Direction;
    charge_attack(b);
    return BPress::Done;
}

// $8FCE36: the attack remembers B (+$12 bit 11) for continued charging and attack on release.
void FieldActors::charge_attack(ActorBlock& b) {
    b.set(ActorWord::Flags, b.get(ActorWord::Flags) | kFlagsCharging);
    attack(current_, b);
}

// $8FCE1E: stand still without a direction; play the idle animation after a random delay.
void FieldActors::idle(ActorBlock& b) {
    const std::uint16_t idle_a = r16(kWramIdleA);
    if (idle_a == 0) return stand(b);
    const std::uint16_t timer = wrap16(saved_idle_ - 1);
    w16(kWramIdleTimer, timer);
    if (timer == 0) {
        bool carry = false;
        w16(kWramIdlePick, wrap16((rng(idle_carry_, carry) | 0xFFF0) + 1));  // $8FCE40
    } else if (!(timer & 0x8000)) {
        return stand(b);
    }
    start_action(b, (r16(kWramIdlePick) & 0x8000) ? idle_a : r16(kWramIdleB));
}

// $8FAB9E: character with +$68 bit 6 in front of the player? Then start its conversation ($8CD232) and return false.
bool FieldActors::talk_search(const ActorBlock& b) {
    const auto dir = static_cast<std::size_t>((b.get(ActorWord::Facing) >> 1) & 7);
    const int px = b.get(ActorWord::X) + tables_.front_dx[dir], py = b.get(ActorWord::Y) + tables_.front_dy[dir];
    const std::uint16_t level = b.get(ActorWord::Level);
    std::size_t n = 0;
    for (std::uint16_t e = r16(kWramChainHead); e != 0; e = r16(e + at(ActorWord::Next))) {
        if (++n > kMaxActors) {
            error_ = kChainBroken;
            return true;
        }
        const auto word = [&](ActorWord f) { return e == current_ ? b.get(f) : r16(e + at(f)); };
        if (!(word(ActorWord::Talk) & kTalkable)) continue;
        if (wrap16(word(ActorWord::Y) - py) >= kTalkReach || wrap16(word(ActorWord::X) - px) >= kTalkReach) continue;
        if (word(ActorWord::Level) != level) continue;
        note_trigger(word(ActorWord::X), word(ActorWord::Y), word(ActorWord::Level));
        events_.push_back({FieldEvent::Kind::Talk, e, current_});
        return false;
    }
    return true;
}

bool FieldActors::find_trigger(std::uint32_t list, int bytes, int x, int y, std::uint16_t& script) const {
    // $8FAC7F: cell plus map offset, compared as bytes with {y0, x0, y1, x1, script} for each entry.
    const auto cx = static_cast<std::uint8_t>((x >> 4) + r16(kWramTriggerDx));
    const auto cy = static_cast<std::uint8_t>((y >> 4) + r16(kWramTriggerDy));
    for (int i = 0; i < bytes; i += 6) {
        const auto byte = [&](int k) { return rom_.byte(list + static_cast<std::uint32_t>(i + k)); };
        if (cy < byte(0) || cx < byte(1) || cy >= byte(2) || cx >= byte(3)) continue;
        script = rom_.word(list + static_cast<std::uint32_t>(i + 4));
        return true;
    }
    return false;
}

// $8FAC35: button trigger 16 pixels in front of the character (jump table $8FC394).
bool FieldActors::button_trigger(const ActorBlock& b) {
    int x = b.get(ActorWord::X), y = b.get(ActorWord::Y);
    const int facing = b.get(ActorWord::Facing);
    if (facing == 0) {
        y -= kTriggerReach;
    } else if (facing <= 6) {
        x += kTriggerReach;
    } else if (facing == 8) {
        y += kTriggerReach;
    } else {
        x -= kTriggerReach;
    }
    std::uint16_t script = 0;
    if (!find_trigger(read_u24(wram_, kWramButtonList), r16(kWramButtonCount), x, y, script)) return false;
    note_trigger(b.get(ActorWord::X), b.get(ActorWord::Y), b.get(ActorWord::Level));
    events_.push_back({FieldEvent::Kind::Button, script, current_});
    return true;
}

// $8FACCF or $8FABEC: position and layer for the script ($2421-$2427).
void FieldActors::note_trigger(std::uint16_t x, std::uint16_t y, std::uint16_t level) {
    w16(kWramTriggerX, x);
    w16(kWramTriggerX + 2, y);
    w16(kWramTriggerX + 4, wrap16((level & 0x30) >> 4));
    w16(kWramTriggerX + 6, wrap16(level & 0x40));
}

// $8FAC62: step trigger; the same one as in the previous frame does not trigger again ($2429).
void FieldActors::step_trigger(const ActorBlock& b) {
    std::uint16_t script = 0;
    if (!find_trigger(read_u24(wram_, kWramStepList), r16(kWramStepCount), b.get(ActorWord::X), b.get(ActorWord::Y),
                      script))
        return;
    if (script == r16(kWramLastStep)) return;
    w16(kWramLastStep, script);
    note_trigger(b.get(ActorWord::X), b.get(ActorWord::Y), b.get(ActorWord::Level));
    events_.push_back({FieldEvent::Kind::Step, script, r16(kWramControlled)});
}

void FieldActors::stand(ActorBlock& b) {  // $90828E
    start_action(b, record(b.get(ActorWord::Stats), kRecStand));
}

void FieldActors::walk(ActorBlock& b) {  // $90824B
    if ((b.get(ActorWord::MaxStep) & 0xFF) == 0) return stand(b);
    start_action(b, record(b.get(ActorWord::Stats), kRecWalk));
}

void FieldActors::run(ActorBlock& b) {  // $9082A8, weiter $908279
    if (!(r16(kWramRunFlags) & kRunAllowed)) return walk(b);
    const std::uint16_t charge = b.get(ActorWord::Charge);
    std::uint16_t c = (b.get(ActorWord::Speed) & kSpeedRunning) ? wrap16(charge - 4) : wrap16((charge >> 1) - 1);
    if (c & 0x8000) {
        pad_.take(r16(kWramRunButton));
        c = 0;
    }
    b.set(ActorWord::Charge, c);
    run_script(b);
}

void FieldActors::run_script(ActorBlock& b) {  // $908279
    if ((b.get(ActorWord::MaxStep) & 0xFF) == 0) return stand(b);
    start_action(b, record(b.get(ActorWord::Stats), kRecRun));
}

// $908124: action table entry for the facing direction; a script that is already running stays.
void FieldActors::start_action(ActorBlock& b, std::uint16_t entry) {
    b.switch_script(action_script(rom_, facing_entry(rom_, entry, b.get(ActorWord::Facing))));
}

void FieldActors::start_held(ActorBlock& b, std::uint16_t entry) {  // $90811B
    b.set(ActorWord::State, wrap16(b.get(ActorWord::State) | kStateNoControl));
    start_action(b, entry);
}

// Opcode $42 ($D08671).
void FieldActors::step(ActorBlock& b, std::int8_t operand) {
    const StepOrder s = step_order(operand, wram_[kWramPhase]);
    const int facing = b.get(ActorWord::Facing) ^ (s.backwards ? 8 : 0);
    do_move(b, s.distance, facing);
}

// Opcode $41 ($D086AE): take a zero-length step on cells with bit 13 (current).
void FieldActors::stop(ActorBlock& b) {
    if (b.get(ActorWord::CellAttr) & kAttrRamp) do_move(b, 0, b.get(ActorWord::Facing));
}

Mover FieldActors::mover(const ActorBlock& b) const {
    Mover m;
    m.kind = kind_of(current_);
    m.state = b.get(ActorWord::State);
    m.flags = b.get(ActorWord::Flags);
    m.speed = b.get(ActorWord::Speed);
    m.level = b.get(ActorWord::Level);
    m.x = b.get(ActorWord::X);
    m.y = b.get(ActorWord::Y);
    m.cell = b.get(ActorWord::Cell);
    m.cell_attr = b.get(ActorWord::CellAttr);
    m.cell_pos = b.get(ActorWord::CellPos);
    m.max_step = b.get(ActorWord::MaxStep);
    return m;
}

MoveContext FieldActors::move_context(const ActorBlock& self, PositionCheck check) {
    const MoveBounds bounds{r16(kWramBounds), r16(kWramBounds + 2), r16(kWramBounds + 4), r16(kWramBounds + 6)};
    return {*grid_, tables_, bounds, [this, &self, check](int x, int y, std::uint16_t level) {
                return actor_free(self, {x, y, level, check == PositionCheck::Landing});
            }};
}

std::optional<std::uint16_t> FieldActors::free_level(evermore::span<std::uint8_t> wram, const CollisionGrid& grid,
                                                     const Spot& spot) {
    if (!attach(wram, grid)) return std::nullopt;
    current_ = spot.figure;
    const ActorBlock self = load(spot.figure);
    std::uint16_t level = 0;
    const bool free = try_at(mover(self), spot.x, spot.y, level, move_context(self));
    grid_ = nullptr;
    wram_ = {};
    if (!free) return std::nullopt;
    return level;
}

void FieldActors::do_move(ActorBlock& b, int distance, int facing) {
    Mover m = mover(b);
    const ActorBlock self = b;
    MoveContext ctx = move_context(self);
    ctx.walk_through_walls = walk_through_walls_ && player_movement_;
    const bool moved = move(m, distance, facing, ctx);
    b.set(ActorWord::Flags, m.flags);
    if (!moved) return;
    apply_position(b, m);
    // $8FC2DF: advance control blocks ($8FA784).
    for (const ActorWord slot : {ActorWord::Attached1, ActorWord::Attached2, ActorWord::Attached3}) {
        if (slot == ActorWord::Attached3 && current_ < kBoy) continue;
        const std::uint16_t control = b.get(slot);
        if (control & 0x8000) continue;
        if (steering_) {
            pending_moved_.push_back(control);  // erst nach einem ganzen Takt (tick)
        } else {
            note("Steuerblock ohne Steuerer ($8FA784)");
        }
    }
}

void FieldActors::apply_position(ActorBlock& b, const Mover& m) {
    b.set(ActorWord::Level, m.level);
    b.set(ActorWord::X, m.x);
    b.set(ActorWord::Y, m.y);
    b.set(ActorWord::Cell, m.cell);
    b.set(ActorWord::CellAttr, m.cell_attr);
    b.set(ActorWord::CellPos, m.cell_pos);
}

// Would self at `to` run into o? Not when the two overlap already where self stands.
bool FieldActors::runs_into(const ActorBlock& self, const ActorBlock& o, Target to) const {
    const std::uint16_t r2 = record(o.get(ActorWord::Stats), kRecRadius);
    if (r2 == 0) return false;
    const int reach = wrap16(r2 + record(self.get(ActorWord::Stats), kRecRadius));
    if (abs16(wrap16(o.get(ActorWord::Y) - to.y)) * 2 >= reach) return false;
    if (abs16(wrap16(o.get(ActorWord::X) - to.x)) >= reach) return false;
    if (abs16(wrap16(o.get(ActorWord::Height) - self.get(ActorWord::Height))) >= kHeightReach) return false;
    const std::uint16_t lv = o.get(ActorWord::Level);
    if (!(lv & 0x40) && (lv ^ to.level) != 0 && !((lv ^ to.level) & 0x40)) return false;
    return to.landing || abs16(wrap16(o.get(ActorWord::Y) - self.get(ActorWord::Y))) * 2 >= reach ||
           abs16(wrap16(o.get(ActorWord::X) - self.get(ActorWord::X))) >= reach;
}

// $8FB41E: other characters at (x, y). The boy and dog check characters before $4E89 in the chain;
// others check the dog (if present) and the boy.
bool FieldActors::actor_free(const ActorBlock& self, Target to) {
    if (record(self.get(ActorWord::Stats), kRecRadius) == 0) return true;
    const auto blocked_by = [&](std::uint16_t address) {
        const ActorBlock o = load(address);
        if (!runs_into(self, o, to)) return false;
        // $8FB4DD: damaging contact only when either side is attacking (+$16 bits 14/15); not implemented.
        if (!to.landing && ((self.get(ActorWord::Speed) | o.get(ActorWord::Speed)) & kSpeedDash))
            note("Berührung mit Angriff ($8FB4DD)");
        return true;
    };
    if (current_ < kBoy) {
        if (r16(kWramDogPresent) != 0 && in_chain(wram_, kDog) && blocked_by(kDog)) return false;
        if (in_chain(wram_, kBoy) && blocked_by(kBoy)) return false;
        return true;
    }
    std::size_t n = 0;
    for (std::uint16_t e = r16(kWramChainHead); e != 0; e = r16(e + at(ActorWord::Next))) {
        if (++n > kMaxActors) {
            error_ = kChainBroken;
            return true;
        }
        if (e < kBoy && blocked_by(e)) return false;
    }
    return true;
}

}  // namespace evermore

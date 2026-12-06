#include "scene/player.h"

#include <algorithm>
#include <stdexcept>

#include "core/bytes.h"

namespace evermore {
namespace {

constexpr std::size_t kWramSize = 0x20000;
constexpr std::size_t kMaxActors = 256;  // Schutz gegen eine kaputte Kette im Abzug

// WRAM des Spiels (Bank $7E, Versatz im Abzug).
constexpr std::size_t kWramChainHead = 0x3DDF, kWramControlled = 0x0F44, kWramPhase = 0x0F38;
constexpr std::size_t kWramPadLatch = 0x0104, kWramPadHeld = 0x0EC8, kWramRng = 0x0133;
constexpr std::size_t kWramRunButton = 0x0B23, kWramAttackButton = 0x0B25, kWramRunFlags = 0x2262;
constexpr std::size_t kWramAttackLock = 0x23BF, kWramChargeMax = 0x0A52, kWramChargeRate = 0x0A54;
constexpr std::size_t kWramDogChargeRate = 0x0A9E, kWramBoyLevelTable = 0x0B0B, kWramDogLevelTable = 0x0B0F;
constexpr std::size_t kWramDogPresent = 0x4F61;
constexpr std::size_t kWramIdleA = 0x1462, kWramIdleB = 0x1464, kWramIdleTimer = 0x1466, kWramIdlePick = 0x1468;
constexpr std::size_t kWramBounds = 0x0F4A;  // $0F4A x min, $0F4C y min, $0F4E x max, $0F50 y max
constexpr std::size_t kWramStepCount = 0x1064, kWramStepList = 0x1066, kWramButtonCount = 0x1069;
constexpr std::size_t kWramButtonList = 0x106B, kWramTriggerDx = 0x0F88, kWramTriggerDy = 0x0F8A;
constexpr std::size_t kWramLastStep = 0x2429;
constexpr std::size_t kWramCamTarget = 0x00BF, kWramCamFrac = 0x0F3A, kWramCamNear = 0x240F, kWramCamWindow = 0x23E9;
constexpr std::size_t kWramViewMax = 0x08F6, kWramCamSpeed = 0x242F, kWramCamForced = 0x242B;
constexpr std::size_t kWramCamLock = 0x0F86, kWramCamLockY = 0x0617, kWramShake = 0x00C5;
constexpr std::size_t kWramSecondTarget = 0x143C, kWramView = 0x0059;
constexpr std::size_t kWramPrioFlag = 0x23C1, kWramHighThreshold = 0x23C5, kWramScrollMode = 0x241F;
constexpr std::size_t kWramBg1 = 0x010E, kWramHudOn = 0x0B77, kWramHudFlags = 0x0B29, kWramPartyFlags = 0x2261;
constexpr std::size_t kWramBg3Scroll = 0x011E;

constexpr std::uint16_t kBoy = 0x4E89, kDog = 0x4F37;
constexpr std::uint32_t kRomStats = 0x8E0000;            // +$60 zeigt in Bank $8E: unter $2000 WRAM, sonst ROM
constexpr std::uint32_t kActionTable = 0xC40000;         // Einträge der Aktionsskripte ($908124)
constexpr std::uint32_t kPartnerChargeTable = 0x8FDD5D;  // $8FCC26: Ladegrenzen je Stufe
constexpr std::size_t kRamRecords = 0x2000;

// Charakterblock (+$60): Typ (Sprungtabelle $8FCB75), Radius, Ladetempo, Skripteinträge.
constexpr int kRecType = 0x03, kRecRadius = 0x0D, kRecCharge = 0x2E, kRecStand = 0x32, kRecWalk = 0x34, kRecRun = 0x36;
constexpr std::uint16_t kTypePlayer = 4;  // $8FCFF3: Junge und Hund, gesteuert über $8FCD1D

// Bits des Figurenblocks.
constexpr std::uint16_t kStateSkip = 0x1000, kStateFrozen = 0x0001, kStateWake = 0x2000, kStateHeld = 0x0800;
constexpr std::uint16_t kStateNoControl = 0x0040, kStateStand = 0x0021;
constexpr std::uint16_t kFlagsClear = 0xFFF8, kFlagsNoStep = 0x1000, kFlagsCharging = 0x0800;
constexpr std::uint16_t kFlagsSpecial8 = 0x0008, kFlagsSpecial40 = 0x0040;
constexpr std::uint16_t kFlags14Attack = 0xF000, kFlags14Clear = 0xFBFF, kFlags14AltPad = 0xC000;
constexpr std::uint16_t kFlags14Run = 0x0800;  // $8FCCD2: gelenkte Figur rennt
constexpr std::uint16_t kSpeedNoCharge = 0x0018, kSpeedPartner = 0x0010, kSpeedRunning = 0x0008;
constexpr std::uint16_t kSpeedDash = 0xC000;
constexpr std::uint16_t kChargeFull = 0x0400;
constexpr std::uint16_t kStrikeable = 0x0900;  // Bits 8-11 = 9: B schlägt nach dem Auslöser zu
constexpr std::uint16_t kTalkable = 0x0040;    // +$68
constexpr int kStepMax = 5;                    // $8FCBD3
constexpr int kTalkReach = 0x21, kTriggerReach = 16;
constexpr int kHeightReach = 0x230;
constexpr std::uint16_t kRunAllowed = 0x0002;
constexpr std::uint16_t kRingBoy = 0x4000, kRingDog = 0x0040, kDogBusy = 0x1021;
constexpr std::uint16_t kIdleBase = 0x04B0, kIdleMask = 0x07FF;

int abs16(std::uint16_t v) {  // BPL; DEC; EOR #$FFFF
    return (v & 0x8000) ? wrap16(-static_cast<int>(v)) : v;
}
std::uint16_t w(std::span<const std::uint8_t> wram, std::size_t at) {
    return read_u16(wram, at);
}
MoverKind kind_of(std::uint16_t address) {
    if (address < kBoy) return MoverKind::Monster;
    return address == kDog ? MoverKind::Dog : MoverKind::Boy;
}

CameraRules camera_rules_from_wram(std::span<const std::uint8_t> wram) {
    CameraRules r;
    r.left = w(wram, kWramCamNear);
    r.right = w(wram, kWramCamNear + 2);
    r.top = w(wram, kWramCamNear + 4);
    r.bottom = w(wram, kWramCamNear + 6);
    r.min_x = w(wram, kWramCamWindow);
    r.min_y = w(wram, kWramCamWindow + 2);
    r.max_x = w(wram, kWramCamWindow + 4);
    r.max_y = w(wram, kWramCamWindow + 6);
    r.view_max_x = w(wram, kWramViewMax);
    r.view_max_y = w(wram, kWramViewMax + 2);
    r.speed = w(wram, kWramCamSpeed);
    r.forced_x = w(wram, kWramCamForced);
    r.forced_y = w(wram, kWramCamForced + 2);
    r.lock_flags = w(wram, kWramCamLock);
    r.lock_y = w(wram, kWramCamLockY);
    r.shake_x = static_cast<std::int16_t>(w(wram, kWramShake));
    r.shake_y = static_cast<std::int16_t>(w(wram, kWramShake + 2));
    return r;
}

}  // namespace

FieldActors::FieldActors(std::span<const std::uint8_t> rom) : rom_(rom), tables_(read_movement_tables(rom)) {}

void FieldActors::restore_from_wram(std::span<const std::uint8_t> wram) {
    require_bytes(wram, 0, kWramSize);
    chain_.clear();
    for (std::size_t e = w(wram, kWramChainHead); e != 0; e = w(wram, e + static_cast<std::size_t>(ActorWord::Next))) {
        if (chain_.size() == kMaxActors) throw std::runtime_error("Figurenkette $7E3DDF länger als 256 Figuren");
        Entity n;
        n.address = static_cast<std::uint16_t>(e);
        require_bytes(wram, e, ActorBlock::kSize);
        std::copy_n(wram.begin() + static_cast<std::ptrdiff_t>(e), ActorBlock::kSize, n.block.bytes.begin());
        chain_.push_back(n);
    }
    controlled_ = w(wram, kWramControlled);
    phase_ = wram[kWramPhase];
    pad_ = PadLatch{};
    pad_.restore(w(wram, kWramPadHeld), w(wram, kWramPadLatch));
    for (std::size_t i = 0; i < rng_.size(); ++i) rng_[i] = w(wram, kWramRng + 2 * i);
    std::copy_n(wram.begin(), kRamRecords, stats_ram_.begin());
    run_button_ = w(wram, kWramRunButton);
    attack_button_ = w(wram, kWramAttackButton);
    run_flags_ = w(wram, kWramRunFlags);
    attack_lock_ = w(wram, kWramAttackLock);
    charge_max_ = w(wram, kWramChargeMax);
    charge_rate_ = w(wram, kWramChargeRate);
    dog_charge_rate_ = w(wram, kWramDogChargeRate);
    boy_level_ = w(wram, kWramBoyLevelTable);
    dog_level_ = w(wram, kWramDogLevelTable);
    dog_present_ = w(wram, kWramDogPresent);
    idle_a_ = w(wram, kWramIdleA);
    idle_b_ = w(wram, kWramIdleB);
    idle_timer_ = w(wram, kWramIdleTimer);
    idle_pick_ = w(wram, kWramIdlePick);
    bounds_ = {w(wram, kWramBounds), w(wram, kWramBounds + 2), w(wram, kWramBounds + 4), w(wram, kWramBounds + 6)};
    step_bytes_ = w(wram, kWramStepCount);
    step_list_ = read_u24(wram, kWramStepList);
    button_bytes_ = w(wram, kWramButtonCount);
    button_list_ = read_u24(wram, kWramButtonList);
    trigger_dx_ = w(wram, kWramTriggerDx);
    trigger_dy_ = w(wram, kWramTriggerDy);
    last_step_ = w(wram, kWramLastStep);
    camera_rules_ = camera_rules_from_wram(wram);
    camera_.x = w(wram, kWramCamTarget);
    camera_.y = w(wram, kWramCamTarget + 2);
    camera_.frac = w(wram, kWramCamFrac);
    second_target_ = w(wram, kWramSecondTarget);
    view_x_ = w(wram, kWramView);
    view_y_ = w(wram, kWramView + 2);
    prio_flag_ = w(wram, kWramPrioFlag);
    view_base_.scroll_mode = w(wram, kWramScrollMode);
    view_base_.bg1_x = w(wram, kWramBg1);
    view_base_.bg1_y = w(wram, kWramBg1 + 2);
    view_base_.high_threshold = w(wram, kWramHighThreshold);
    hud_on_ = w(wram, kWramHudOn);
    hud_flags_ = w(wram, kWramHudFlags);
    party_flags_ = w(wram, kWramPartyFlags);
    bg3_scroll_ = w(wram, kWramBg3Scroll);
    events_.clear();
}

const ActorBlock* FieldActors::find(std::uint16_t address) const {
    for (const Entity& e : chain_)
        if (e.address == address) return &e.block;
    return nullptr;
}

ActorBlock* FieldActors::find(std::uint16_t address) {
    for (Entity& e : chain_)
        if (e.address == address) return &e.block;
    return nullptr;
}

std::uint16_t FieldActors::record(std::uint16_t stats, int offset) const {
    const int at = stats + offset;
    if (at + 1 < static_cast<int>(kRamRecords)) return read_u16(stats_ram_, static_cast<std::size_t>(at));
    return rom_.word(kRomStats | static_cast<std::uint16_t>(at));
}

std::uint16_t FieldActors::rng(bool carry_in, bool& carry_out) {
    // $80859B: vier Wörter ($0133 = [0] bis $0139 = [3]), jedes rotiert und um das nächste erhöht.
    bool carry = carry_in;
    auto step = [&](std::size_t src, std::size_t inc, std::size_t add) {
        std::uint32_t a = rng_[src];
        const bool out = (a & 0x8000) != 0;
        a = ((a << 1) | (carry ? 1u : 0u)) & 0xFFFF;
        if (out) rng_[inc] = wrap16(rng_[inc] + 1);
        a += rng_[add] + (out ? 1u : 0u);
        carry = a > 0xFFFF;
        rng_[src] = wrap16(static_cast<int>(a));
        return rng_[src];
    };
    step(3, 2, 1);
    step(2, 1, 0);
    step(1, 0, 2);
    const std::uint16_t r = step(0, 3, 3);
    carry_out = carry;
    return r;
}

void FieldActors::tick(std::uint16_t held, const CollisionGrid& grid) {
    events_.clear();
    grid_ = &grid;
    pad_.update(held);  // NMI ($80847A)
    phase_ = next_phase(tables_, phase_);
    for (Entity& e : chain_) {
        current_ = e.address;
        ActorBlock& b = e.block;
        prelude(b);
        const std::uint16_t state = b.get(ActorWord::State);
        if (state & kStateSkip) continue;
        const std::uint16_t flags = b.get(ActorWord::Flags);
        if (flags & (kFlagsSpecial8 | kFlagsSpecial40)) ++unsupported_;  // $8FC185, $8FC150
        if (state & (kStateWake | kStateFrozen)) {
            if (state & kStateFrozen) continue;
            b.set(ActorWord::State, wrap16((state | kStateFrozen) & ~kStateWake));
        }
        control(e);
        pending_moved_.clear();
        const AnimTick t = anim_tick(rom_, b, e.address, this);
        if (!t.complete || !t.outside.empty()) ++unsupported_;
        // Fortschritt der Steuerblöcke ($8FA784) erst, wenn der Takt ganz übernommen ist: ein verworfener Takt darf
        // nicht auf Steuerblöcke anderer wirken. Im Original läuft er gleich nach dem Schritt mitten im Takt.
        if (t.complete)
            for (const std::uint16_t control : pending_moved_) steering_->moved(*this, e.address, b, control);
        pending_moved_.clear();
    }
    if (const ActorBlock* p = find(controlled_)) {  // $8FB01E
        if (!(p->get(ActorWord::State) & kStateStand)) {
            if (p->get(ActorWord::CellAttr) & kAttrStep) {
                step_trigger(*p);
            } else {
                last_step_ = 0xFFFF;
            }
        }
    }
    follow_camera();
    grid_ = nullptr;
}

// $8FAF96-$8FAFCD: Zellwort unter der Figur, Höhe ($1E mit Steigen $20), Zeitzähler $36/$38.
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

// $8FCBB3: Steuerung einer Figur.
void FieldActors::control(Entity& e) {
    ActorBlock& b = e.block;
    old_state_ = b.get(ActorWord::State);
    b.set(ActorWord::State, wrap16(old_state_ & ~kStateHeld));
    old_flags_ = b.get(ActorWord::Flags);
    const std::uint16_t flags = wrap16(old_flags_ & kFlagsClear);
    b.set(ActorWord::Flags, flags);
    b.set(ActorWord::MaxStep, (flags & kFlagsNoStep) ? 0 : kStepMax);
    if (b.get(ActorWord::Hp) == 0) {
        b.set(ActorWord::Charge, 0);
    } else if (!(b.get(ActorWord::Speed) & kSpeedNoCharge)) {
        const std::uint16_t charge = b.get(ActorWord::Charge);
        if (cmp_negative(charge, kChargeFull)) {
            const std::uint16_t c = wrap16(charge + record(b.get(ActorWord::Stats), kRecCharge));
            b.set(ActorWord::Charge,
                  cmp_negative(c, kChargeFull) ? c : kChargeFull);  // $0B47 (Ton) beim Vollwerden fehlt
        }
    }
    if (e.address >= kBoy && e.address != controlled_) charge_partner(e.address);
    if (old_state_ & kStateNoControl) return;
    b.set(ActorWord::Flags14, wrap16(b.get(ActorWord::Flags14) & kFlags14Clear));
    if (const std::uint16_t partner = b.get(ActorWord::Partner)) {
        const ActorBlock* p = find(partner);
        if (!p || !(p->get(ActorWord::Speed) & kSpeedPartner)) b.set(ActorWord::Partner, 0);
    }
    if (const std::uint16_t control = b.get(ActorWord::Attached2); !(control & 0x8000)) {  // $8FCCCA: Steuerblock
        if (!steering_) {
            ++unsupported_;
            return;
        }
        steering_->steer(*this, e.address, b, control);
        if (b.get(ActorWord::Flags14) & kFlags14Run) return run_script(b);
        return walk(b);
    }
    if (b.get(ActorWord::State) & kStateStand) return stand(b);
    if (e.address < kBoy && (b.get(ActorWord::Flags14) & kFlags14Attack)) {  // $8FD284
        ++unsupported_;
        return;
    }
    // $8FCFF3: gesteuert über die Tasten; der Hund als Spielerfigur ($8FCE61) und alle anderen Ziele der
    // Sprungtabelle $8FCB75 (Gegner, Begleiter) fehlen.
    const bool player_type = record(b.get(ActorWord::Stats), kRecType) == kTypePlayer;
    if (player_type && e.address == controlled_ && e.address == kBoy) return player_input(b);
    if (player_type && e.address != controlled_ && steering_)
        return steering_->partner(*this, e.address, b, b.get(ActorWord::Attached3));
    ++unsupported_;
}

// $8FCC16-$8FCC66: der nicht gesteuerte Partner lädt bis zur Grenze seiner Stufe nach.
void FieldActors::charge_partner(std::uint16_t address) {
    ActorBlock* p = nullptr;
    for (Entity& e : chain_)
        if (e.address == (address == kDog ? kDog : kBoy)) p = &e.block;
    if (!p) return;
    const std::uint16_t charge = p->get(ActorWord::Charge);
    if (cmp_negative(charge, kChargeFull)) return;
    const std::uint16_t level = address == kDog ? dog_level_ : boy_level_;
    const std::uint16_t limit = rom_.word(kPartnerChargeTable + level);
    if (!cmp_negative(charge, limit)) return;
    const std::uint16_t c = wrap16(charge + (address == kDog ? dog_charge_rate_ : charge_rate_) - 3);
    p->set(ActorWord::Charge, cmp_negative(c, limit) ? c : limit);
}

// $8FCD1D: Spielerfigur nach den Tasten.
void FieldActors::player_input(ActorBlock& b) {
    bool carry = false;
    saved_idle_ = idle_timer_;
    const std::uint16_t r = rng(true, carry);  // Übertrag aus CPY $0F44 (gleich)
    idle_timer_ = wrap16((r & kIdleMask) + kIdleBase + (carry ? 1 : 0));
    carry = false;
    const std::uint16_t held = pad_.held();
    if ((old_flags_ & kFlagsCharging) && (attack_button_ & held) &&
        !cmp_negative(b.get(ActorWord::Charge), kChargeFull)) {
        std::uint16_t c = wrap16(b.get(ActorWord::Charge) + charge_rate_ - 3);
        carry = c >= charge_max_;
        if (carry) c = charge_max_;
        b.set(ActorWord::Charge, c);
    }
    if (const int pad = (pad_.latched() >> 8) & 0xF) {
        const bool alt = (b.get(ActorWord::Flags14) & kFlags14AltPad) != 0;
        b.set(ActorWord::Facing,
              (alt ? tables_.facing_of_pad_alt : tables_.facing_of_pad)[static_cast<std::size_t>(pad)]);
    }
    if (pad_.take(kRingBoy)) events_.push_back({FieldEvent::Kind::Ring, kBoy, kBoy});
    const ActorBlock* dog = find(kDog);
    if (!(dog && (dog->get(ActorWord::State) & kDogBusy)) && pad_.take(kRingDog))
        events_.push_back({FieldEvent::Kind::Ring, kDog, kDog});
    if (pad_.take(attack_button_)) {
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
    if (old_flags_ & kFlagsCharging) {
        if (!(held & attack_button_)) {
            if (b.get(ActorWord::Charge) >= kChargeFull + 1) {
                ++unsupported_;  // geladener Angriff $8FCE31
                return;
            }
            b.set(ActorWord::Flags, wrap16(b.get(ActorWord::Flags) & ~kFlagsCharging));
        }
    }
    directions(b);
}

// $8FCE09: mit Richtung laufen (mit dem Laufknopf rennen), sonst Ruhe.
void FieldActors::directions(ActorBlock& b) {
    if (pad_.latched() & kPadDirections) {
        if (pad_.latched() & run_button_) return run(b);
        return walk(b);
    }
    idle(b);
}

// B ($8FCDA2): Figur ansprechen, sonst die Zelle vor der Figur (Knopfauslöser), sonst Angriff ($8FCE31).
FieldActors::BPress FieldActors::press_b(ActorBlock& b) {
    if (!talk_search(b)) return BPress::Idle;
    const std::uint16_t pos = b.get(ActorWord::CellPos);
    int cell = ((pos >> 8) * (grid_->width & 0xFF) + (pos & 0xFF)) * 2;
    // Sprungtabelle $8FC338: Nachbarzelle nach der Richtung, schräg zählt waagerecht.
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
    const std::uint16_t attr = grid_->attribute(cell / 2);
    if (attr & kAttrButton) {
        button_trigger(b);
        if (((attr ^ kStrikeable) & kAttrCross) != 0) return BPress::Continue;
    }
    if (attack_lock_ != 0) return BPress::Direction;
    ++unsupported_;  // Angriff ($9082D8) ohne Nachbau
    return BPress::Done;
}

// $8FCE1E: ohne Richtung stehen; nach einer zufälligen Wartezeit die Ruheanimation.
void FieldActors::idle(ActorBlock& b) {
    if (idle_a_ == 0) return stand(b);
    idle_timer_ = wrap16(saved_idle_ - 1);
    if (idle_timer_ == 0) {
        // Übertrag in den Zufall: Annahme, nicht verifiziert (im Original hängt er vom Weg durch $8FCD1D ab).
        bool carry = false;
        idle_pick_ = wrap16((rng(false, carry) | 0xFFF0) + 1);
    } else if (!(idle_timer_ & 0x8000)) {
        return stand(b);
    }
    start_action(b, (idle_pick_ & 0x8000) ? idle_a_ : idle_b_);
}

// $8FAB9E: Figur mit +$68 Bit 6 vor der Spielerfigur? Dann ihr Gespräch ($8CD232) und false.
bool FieldActors::talk_search(const ActorBlock& b) {
    const auto f = static_cast<std::size_t>((b.get(ActorWord::Facing) >> 1) & 7);
    const int px = b.get(ActorWord::X) + tables_.front_dx[f], py = b.get(ActorWord::Y) + tables_.front_dy[f];
    const std::uint16_t level = b.get(ActorWord::Level);
    for (const Entity& e : chain_) {
        const ActorBlock& o = e.block;
        if (!(o.get(ActorWord::Talk) & kTalkable)) continue;
        if (wrap16(o.get(ActorWord::Y) - py) >= kTalkReach || wrap16(o.get(ActorWord::X) - px) >= kTalkReach) continue;
        if (o.get(ActorWord::Level) != level) continue;
        events_.push_back({FieldEvent::Kind::Talk, e.address, current_});
        return false;
    }
    return true;
}

bool FieldActors::find_trigger(std::uint32_t list, int bytes, int x, int y, std::uint16_t& script) const {
    // $8FAC7F: Zelle plus Versatz der Karte, verglichen als Byte mit {y0, x0, y1, x1, Skript} je Eintrag.
    const auto cx = static_cast<std::uint8_t>((x >> 4) + trigger_dx_);
    const auto cy = static_cast<std::uint8_t>((y >> 4) + trigger_dy_);
    for (int i = 0; i < bytes; i += 6) {
        const auto at = [&](int k) { return rom_.byte(list + static_cast<std::uint32_t>(i + k)); };
        if (cy < at(0) || cx < at(1) || cy >= at(2) || cx >= at(3)) continue;
        script = rom_.word(list + static_cast<std::uint32_t>(i + 4));
        return true;
    }
    return false;
}

// $8FAC35: Knopfauslöser 16 Pixel vor der Figur (Sprungtabelle $8FC394).
void FieldActors::button_trigger(const ActorBlock& b) {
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
    if (find_trigger(button_list_, button_bytes_, x, y, script))
        events_.push_back({FieldEvent::Kind::Button, script, current_});
}

// $8FAC62: Trittauslöser; derselbe wie im Bild davor löst nicht neu aus ($2429).
void FieldActors::step_trigger(const ActorBlock& b) {
    std::uint16_t script = 0;
    if (!find_trigger(step_list_, step_bytes_, b.get(ActorWord::X), b.get(ActorWord::Y), script)) return;
    if (script == last_step_) return;
    last_step_ = script;
    events_.push_back({FieldEvent::Kind::Step, script, controlled_});
}

void FieldActors::stand(ActorBlock& b) {  // $90828E
    start_action(b, record(b.get(ActorWord::Stats), kRecStand));
}

void FieldActors::walk(ActorBlock& b) {  // $90824B
    if ((b.get(ActorWord::MaxStep) & 0xFF) == 0) return stand(b);
    start_action(b, record(b.get(ActorWord::Stats), kRecWalk));
}

void FieldActors::run(ActorBlock& b) {  // $9082A8, weiter $908279
    if (!(run_flags_ & kRunAllowed)) return walk(b);
    const std::uint16_t charge = b.get(ActorWord::Charge);
    std::uint16_t c = (b.get(ActorWord::Speed) & kSpeedRunning) ? wrap16(charge - 4) : wrap16((charge >> 1) - 1);
    if (c & 0x8000) {
        pad_.take(run_button_);
        c = 0;
    }
    b.set(ActorWord::Charge, c);
    run_script(b);
}

void FieldActors::run_script(ActorBlock& b) {  // $908279
    if ((b.get(ActorWord::MaxStep) & 0xFF) == 0) return stand(b);
    start_action(b, record(b.get(ActorWord::Stats), kRecRun));
}

// $908124: Eintrag der Aktionstabelle in Bank $C4 (Zeiger, Bank, Flags); Bit 15 acht Richtungen, Bit 14 vier.
// Läuft das Skript schon (Schleifenmarke und Bank gleich), bleibt es.
void FieldActors::start_action(ActorBlock& b, std::uint16_t entry) {
    std::uint32_t at = entry;
    const std::uint16_t flags = rom_.word(kActionTable | static_cast<std::uint16_t>(at + 2));
    const std::uint16_t facing = b.get(ActorWord::Facing);
    if (flags & 0x8000) {
        at = wrap16(static_cast<int>(at) + 2 * facing);
    } else if (flags & 0x4000) {
        at = wrap16(static_cast<int>(at) + tables_.four_way[(facing >> 1) & 7]);
    }
    const std::uint16_t ptr = rom_.word(kActionTable | at);
    const std::uint8_t bank = rom_.byte(kActionTable | static_cast<std::uint16_t>(at + 2));
    if (ptr == b.get(ActorWord::AnimLoop) && bank == (b.script() >> 16)) return;
    b.start_script(static_cast<std::uint32_t>(bank) << 16 | ptr);
}

// Opcode $42 ($D08671).
void FieldActors::step(ActorBlock& b, std::int8_t operand) {
    const StepOrder s = step_order(operand, phase_);
    const int facing = b.get(ActorWord::Facing) ^ (s.backwards ? 8 : 0);
    do_move(b, s.distance, facing);
}

// Opcode $41 ($D086AE): auf Zellen mit Bit 13 (Strömung) ein Schritt der Länge 0.
void FieldActors::stop(ActorBlock& b) {
    if (b.get(ActorWord::CellAttr) & kAttrRamp) do_move(b, 0, b.get(ActorWord::Facing));
}

void FieldActors::do_move(ActorBlock& b, int distance, int facing) {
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
    const ActorBlock self = b;
    const MoveContext ctx{*grid_, tables_, bounds_,
                          [&](int x, int y, std::uint16_t level) { return actor_free(self, x, y, level); }};
    const bool moved = move(m, distance, facing, ctx);
    b.set(ActorWord::Flags, m.flags);
    if (!moved) return;
    b.set(ActorWord::Level, m.level);
    b.set(ActorWord::X, m.x);
    b.set(ActorWord::Y, m.y);
    b.set(ActorWord::Cell, m.cell);
    b.set(ActorWord::CellAttr, m.cell_attr);
    b.set(ActorWord::CellPos, m.cell_pos);
    // $8FC2DF: Fortschritt der Steuerblöcke ($8FA784).
    for (const ActorWord slot : {ActorWord::Attached1, ActorWord::Attached2, ActorWord::Attached3}) {
        if (slot == ActorWord::Attached3 && current_ < kBoy) continue;
        const std::uint16_t control = b.get(slot);
        if (control & 0x8000) continue;
        if (steering_) {
            pending_moved_.push_back(control);  // erst nach einem ganzen Takt (tick)
        } else {
            ++unsupported_;
        }
    }
}

// $8FB41E: andere Figuren an (x, y). Der Junge und der Hund prüfen gegen Figuren vor $4E89 in der Kette, die
// übrigen gegen Hund (wenn da) und Jungen. Wer schon überlappt, darf weiter.
bool FieldActors::actor_free(const ActorBlock& self, int x, int y, std::uint16_t level) {
    const std::uint16_t radius = record(self.get(ActorWord::Stats), kRecRadius);
    if (radius == 0) return true;
    const auto hits = [&](const ActorBlock& o) {
        const std::uint16_t r2 = record(o.get(ActorWord::Stats), kRecRadius);
        if (r2 == 0) return false;
        const int reach = wrap16(r2 + radius);
        if (abs16(wrap16(o.get(ActorWord::Y) - y)) * 2 >= reach) return false;
        if (abs16(wrap16(o.get(ActorWord::X) - x)) >= reach) return false;
        if (abs16(wrap16(o.get(ActorWord::Height) - self.get(ActorWord::Height))) >= kHeightReach) return false;
        const std::uint16_t lv = o.get(ActorWord::Level);
        if (!(lv & 0x40) && (lv ^ level) != 0 && !((lv ^ level) & 0x40)) return false;
        if (abs16(wrap16(o.get(ActorWord::Y) - self.get(ActorWord::Y))) * 2 < reach &&
            abs16(wrap16(o.get(ActorWord::X) - self.get(ActorWord::X))) < reach)
            return false;
        return true;
    };
    const auto blocked_by = [&](const ActorBlock& o) {
        if (!hits(o)) return false;
        // $8FB4DD: Berührung mit Wirkung nur, wenn eine Seite angreift (+$16 Bit 14/15); ohne Nachbau.
        if ((self.get(ActorWord::Speed) | o.get(ActorWord::Speed)) & kSpeedDash) ++unsupported_;
        return true;
    };
    if (current_ < kBoy) {
        if (dog_present_ != 0)
            if (const ActorBlock* d = find(kDog); d && blocked_by(*d)) return false;
        if (const ActorBlock* p = find(kBoy); p && blocked_by(*p)) return false;
        return true;
    }
    for (const Entity& e : chain_)
        if (e.address < kBoy && blocked_by(e.block)) return false;
    return true;
}

void FieldActors::follow_camera() {
    std::array<std::array<std::uint16_t, 2>, 2> targets{};
    std::size_t n = 0;
    for (const std::uint16_t a : {controlled_, second_target_}) {
        if (a == 0) continue;
        if (const ActorBlock* p = find(a)) targets[n++] = {p->get(ActorWord::X), p->get(ActorWord::Y)};
    }
    const auto v = camera_.step(camera_rules_, std::span(targets.data(), n));
    view_x_ = v[0];
    view_y_ = v[1];
}

std::vector<Actor> FieldActors::actors() const {
    std::vector<Actor> out;
    out.reserve(chain_.size());
    for (const Entity& e : chain_) out.push_back(e.block.actor(prio_flag_));
    return out;
}

ActorView FieldActors::view() const {
    ActorView v = view_base_;
    v.cam_x = view_x_;
    v.cam_y = view_y_;
    return v;
}

// $8FC5CD-$8FC615: Figur des Jungen im HUD, Lage aus seinem HUD-Platz (+$8E zeigt auf Spalte und Zeile).
HudFigure FieldActors::hud_figure() const {
    HudFigure h;
    const ActorBlock* boy = find(kBoy);
    if (!boy || hud_on_ == 0 || !(hud_flags_ & 1) || (party_flags_ & 2)) return h;
    const std::size_t slot = boy->get(ActorWord::HudSlot);
    if (slot + 3 >= kRamRecords) return h;
    h.visible = true;
    h.metasprite =
        boy->get(ActorWord::HudSprite) | static_cast<std::uint32_t>(boy->get(ActorWord::HudSpriteBank) & 0xFF) << 16;
    h.x = wrap16((read_u16(stats_ram_, slot) - 2) * 8);
    const std::uint16_t row = wrap16(read_u16(stats_ram_, slot + 2) * 8);
    // SEP #$21: 8 Bit abziehen mit gesetztem Übertrag, das obere Byte bleibt.
    h.y = wrap16((row & 0xFF00) | ((row - bg3_scroll_) & 0xFF));
    h.attr = static_cast<std::uint8_t>(boy->get(ActorWord::Attributes) | 0x30);
    return h;
}

}  // namespace evermore

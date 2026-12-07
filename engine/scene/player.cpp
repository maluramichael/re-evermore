#include "scene/player.h"

#include <algorithm>
#include <array>
#include <format>

#include "core/bytes.h"
#include "scene/figure_ram.h"
#include "scene/steering.h"
#include "script/vm.h"

namespace evermore {
namespace {

constexpr std::size_t kWramSize = 0x20000;
constexpr std::size_t kMaxActors = 256;  // Schutz gegen eine kaputte Kette im Abbild

// WRAM des Spiels (Bank $7E, Versatz im Abbild).
constexpr std::size_t kWramChainHead = 0x3DDF, kWramControlled = 0x0F44, kWramPhase = 0x0F38;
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

// Charakterblock (+$60): Typ (Sprungtabelle $8FCB75), Radius, Ladetempo, Skripteinträge.
constexpr int kRecType = 0x03, kRecRadius = 0x0D, kRecCharge = 0x2E, kRecStand = 0x32, kRecWalk = 0x34, kRecRun = 0x36;
constexpr std::uint16_t kTypeMonster = 0;  // $8FD2F5: Gegner wie die Guardbots
constexpr std::uint16_t kTypePlayer = 4;   // $8FCFF3: der Junge, gesteuert über $8FCD1D
constexpr std::uint16_t kTypeDog = 6;      // $8FD03D: der Hund, als Begleiter über seine Spur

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
constexpr std::uint16_t kStrikeable = 0x0900;  // Bits 8-11 = 9: B schlägt nach dem Auslöser zu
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

// Steht address in der Kette ab $3DDF? Eine Kette ohne Ende meldet run_chain als Fehler; hier zählt sie als nein.
bool in_chain(Bytes wram, std::uint16_t address) {
    std::size_t n = 0;
    for (std::uint16_t e = w(wram, kWramChainHead); e != 0 && ++n <= kMaxActors; e = w(wram, e + at(ActorWord::Next)))
        if (e == address) return true;
    return false;
}

CameraRules camera_rules_from_wram(Bytes wram) {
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

FieldActors::FieldActors(std::span<const std::uint8_t> rom)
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
    // Platz 16 Bit plus $AE liegt immer im Abbild (attach prüft 128 KB).
    ActorBlock b;
    std::copy_n(wram_.begin() + address, ActorBlock::kSize, b.bytes.begin());
    return b;
}

// Zurück ins Abbild nur, was der Zug geändert hat: ein Nebenfigurenblock ist $8E Byte lang, die Arbeitskopie $AE;
// so überschreibt sie den Anfang des nächsten Blocks nicht mit altem Stand, Schreibzugriffe über das Ende (wie im
// Original in den nächsten Block) bleiben.
void FieldActors::store(std::uint16_t address, const ActorBlock& before, const ActorBlock& after) {
    for (std::size_t i = 0; i < ActorBlock::kSize; ++i)
        if (after.bytes[i] != before.bytes[i]) wram_[address + i] = after.bytes[i];
}

std::uint16_t FieldActors::record(std::uint16_t stats, int offset) const {
    const int a = stats + offset;
    if (a + 1 < static_cast<int>(kRamRecords)) return r16(static_cast<std::size_t>(a));
    return rom_.word(kRomStats | static_cast<std::uint16_t>(a));
}

std::uint16_t FieldActors::rng(bool carry_in, bool& carry_out) {
    carry_out = carry_in;
    return script::random_step(wram_, carry_out);  // $80859B
}

bool FieldActors::attach(std::span<std::uint8_t> wram, const CollisionGrid& grid) {
    if (!error_.empty()) return false;  // angehalten wie eine VM nach einem Fehler
    if (wram.size() < kWramSize) {
        error_ = "WRAM-Abbild kürzer als 128 KB";
        return false;
    }
    events_.clear();
    palette_requests_.clear();
    wram_ = wram;
    grid_ = &grid;
    pad_.restore(r16(kWramPadHeld), r16(kWramPadLatch));
    return true;
}

void FieldActors::pass(std::span<std::uint8_t> wram, const CollisionGrid& grid) {
    if (!attach(wram, grid)) return;
    run_chain();
    grid_ = nullptr;
    wram_ = {};
}

void FieldActors::animate(std::span<std::uint8_t> wram, const CollisionGrid& grid, std::uint16_t address) {
    if (!attach(wram, grid)) return;
    current_ = address;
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

void FieldActors::tick(std::span<std::uint8_t> wram, std::uint16_t held, const CollisionGrid& grid) {
    figures(wram, held, grid);
    if (!error_.empty()) return;
    if (!palette_requests_.empty()) note("Effektpalette $4B ($90CD7F) in der Kartenszene");
    camera(wram);
}

void FieldActors::camera(std::span<std::uint8_t> wram) {
    if (!error_.empty() || wram.size() < kWramSize) return;
    wram_ = wram;
    follow_camera();
    wram_ = {};
}

void FieldActors::figures(std::span<std::uint8_t> wram, std::uint16_t held, const CollisionGrid& grid) {
    if (!attach(wram, grid)) return;
    pad_.update(held);  // NMI ($80847A)
    run_chain();
    if (!error_.empty()) {
        grid_ = nullptr;
        wram_ = {};
        return;
    }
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
    w16(kWramPadHeld, pad_.held());
    w16(kWramPadLatch, pad_.latched());
    grid_ = nullptr;
    wram_ = {};
}

// $8FAF5F: Bildtakt, dann je Figur der Kette ihr Zug auf einem Arbeitsblock.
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
        // $4B (Effektpalette) geht als Bitte an den Aufrufer (palette_requests), alles andere ohne Nachbau zählt.
        std::string outside = t.outside;
        for (std::size_t p = outside.find("4B "); p != std::string::npos; p = outside.find("4B ")) outside.erase(p, 3);
        if (!t.complete) note(std::format("Animation nicht nachgebaut (Opcode ${:02X})", t.stopped_at));
        if (t.complete && !outside.empty()) note("Animation mit fremder Wirkung: " + outside);
        finish_effects(t.complete, b);
        if (t.complete) request_palettes(address, t);
        if (t.complete) wake(t);
        // Fortschritt der Steuerblöcke ($8FA784) erst, wenn der Takt ganz übernommen ist: ein verworfener Takt darf
        // nicht auf Steuerblöcke anderer wirken. Im Original läuft er gleich nach dem Schritt mitten im Takt.
        if (t.complete)
            for (const std::uint16_t control : pending_moved_) steering_->moved(*this, address, b, control);
        pending_moved_.clear();
    };
    std::size_t n = 0;
    for (std::uint16_t e = r16(kWramChainHead); e != 0; e = r16(e + at(ActorWord::Next))) {
        if (++n > kMaxActors) {
            error_ = kChainBroken;
            return;
        }
        current_ = e;
        ActorBlock b = load(e);
        const ActorBlock before = b;
        turn(e, b);
        store(e, before, b);
    }
}

void FieldActors::request_palettes(std::uint16_t address, const AnimTick& t) {
    if (t.palette_request) palette_requests_.push_back({address, t.palette_request, -1});
    if (t.row_palette) palette_requests_.push_back({address, t.row_palette, 3});
    if (t.row2_palette) palette_requests_.push_back({address, t.row2_palette, 2});
}

// $8CD3D9 aus dem Animationsbefehl $53: der Slot, der auf das Ende der Animation wartet, bekommt seine Bits.
void FieldActors::wake(const AnimTick& t) {
    if (t.wake_slot != 0) script::wake_slot(wram_, t.wake_slot, t.wake_bits);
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
void FieldActors::control(std::uint16_t address, ActorBlock& b) {
    const std::uint16_t old_state = b.get(ActorWord::State);
    w16(figure_ram::kOldState, old_state);
    b.set(ActorWord::State, wrap16(old_state & ~kStateHeld));
    const std::uint16_t old_flags = b.get(ActorWord::Flags);
    w16(figure_ram::kOldFlags, old_flags);
    const std::uint16_t flags = wrap16(old_flags & kFlagsClear);
    b.set(ActorWord::Flags, flags);
    b.set(ActorWord::MaxStep, (flags & kFlagsNoStep) ? 0 : kStepMax);
    if (b.get(ActorWord::Hp) == 0) {
        b.set(ActorWord::Charge, 0);
    } else if (!(b.get(ActorWord::Speed) & kSpeedNoCharge)) {
        const std::uint16_t charge = b.get(ActorWord::Charge);
        if (cmp_negative(charge, kChargeFull)) {
            const std::uint16_t c = wrap16(charge + record(b.get(ActorWord::Stats), kRecCharge));
            // $8FCC00: wird die gesteuerte Figur voll, zählen Blitz und Klang los (scene/charge_glow).
            if (!cmp_negative(c, kChargeFull) && address == r16(kWramControlled)) w16(kWramChargeTimer, kChargeFlash);
            b.set(ActorWord::Charge, cmp_negative(c, kChargeFull) ? c : kChargeFull);
        }
    }
    const std::uint16_t controlled = r16(kWramControlled);
    if (address >= kBoy && address != controlled) charge_partner(address, b);
    if (old_state & kStateNoControl) return;
    b.set(ActorWord::Flags14, wrap16(b.get(ActorWord::Flags14) & kFlags14Clear));
    if (const std::uint16_t partner = b.get(ActorWord::Partner)) {
        if (!in_chain(wram_, partner) || !(r16(partner + at(ActorWord::Speed)) & kSpeedPartner))
            b.set(ActorWord::Partner, 0);
    }
    if (const std::uint16_t control = b.get(ActorWord::Attached2); !(control & 0x8000)) {  // $8FCCCA: Steuerblock
        if (!steering_) {
            note("Steuerblock +$6C ohne Steuerer ($8FCCCA)");
            return;
        }
        steering_->steer(*this, address, b, control);
        if (b.get(ActorWord::Flags14) & kFlags14Run) return run_script(b);
        return walk(b);
    }
    if (b.get(ActorWord::State) & kStateStand) return stand(b);
    if (address < kBoy && (b.get(ActorWord::Flags14) & kFlags14Attack)) {  // $8FD284
        note("Angriff einer Nebenfigur ($8FD284)");
        return;
    }
    // $8FCFF3: gesteuert über die Tasten; der Hund als Spielerfigur ($8FCE61) und alle anderen Ziele der Sprungtabelle
    // $8FCB75 fehlen.
    const std::uint16_t type = record(b.get(ActorWord::Stats), kRecType) & 0xFF;
    if (type == kTypeMonster && address < kBoy && steering_)
        return steering_->monster(*this, address, b, rom_.byte(b.script()));
    if (type == kTypePlayer && address == controlled && address == kBoy) return player_input(b);
    if (type == kTypeDog && address != controlled && steering_)
        return steering_->partner(*this, address, b, b.get(ActorWord::Attached3));
    note("Steuerung nach Typ ($8FCB75)");
}

// $8FCC16-$8FCC66: der nicht gesteuerte Partner (Junge oder Hund, die Figur in Arbeit) lädt bis zur Grenze seiner
// Stufe nach.
void FieldActors::charge_partner(std::uint16_t address, ActorBlock& b) {
    const std::uint16_t charge = b.get(ActorWord::Charge);
    if (cmp_negative(charge, kChargeFull)) return;
    const std::uint16_t level = r16(address == kDog ? kWramDogLevelTable : kWramBoyLevelTable);
    const std::uint16_t limit = rom_.word(kPartnerChargeTable + level);
    if (!cmp_negative(charge, limit)) return;
    const std::uint16_t rate = r16(address == kDog ? kWramDogChargeRate : kWramChargeRate);
    const std::uint16_t c = wrap16(charge + rate - 3);
    b.set(ActorWord::Charge, cmp_negative(c, limit) ? c : limit);
}

// $8FCD1D: Spielerfigur nach den Tasten.
void FieldActors::player_input(ActorBlock& b) {
    bool carry = false;
    saved_idle_ = r16(kWramIdleTimer);
    const std::uint16_t r = rng(true, carry);  // Übertrag aus CPY $0F44 (gleich)
    w16(kWramIdleTimer, wrap16((r & kIdleMask) + kIdleBase + (carry ? 1 : 0)));
    // Das C-Flag läuft von hier bis zum Zufall der Ruheanimation ($8FCE40). $8FB245 ADC #$04B0 läuft nie über.
    idle_carry_ = false;
    const std::uint16_t held = pad_.held();
    const std::uint16_t attack_button = r16(kWramAttackButton);
    if ((r16(figure_ram::kOldFlags) & kFlagsCharging) && (attack_button & held)) {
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
    if (r16(figure_ram::kOldFlags) & kFlagsCharging) {
        if (!(held & attack_button)) {
            idle_carry_ = b.get(ActorWord::Charge) >= kChargeFull + 1;  // $8FCDFE CMP #$0401
            if (idle_carry_) {                                          // geladener Angriff $8FCE31
                if (r16(kWramAttackLock) != 0) return directions(b);
                return charge_attack(b);
            }
            b.set(ActorWord::Flags, wrap16(b.get(ActorWord::Flags) & ~kFlagsCharging));
        }
    }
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

// B ($8FCDA2): Figur ansprechen, sonst die Zelle vor der Figur (Knopfauslöser), sonst Angriff ($8FCE31).
FieldActors::BPress FieldActors::press_b(ActorBlock& b) {
    if (!talk_search(b)) {
        idle_carry_ = false;  // $8FAC12 CLC
        return BPress::Idle;
    }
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
    // C-Flag der Sprungziele: die Zelltabelle liegt in Bank $7F, Versatz und Versatz plus Zeile bleiben unter 64 KB.
    // Deshalb setzt es nur oben ($8FC30E SEC, SBC $0F48), außer in der obersten Zeile.
    idle_carry_ = facing == 0 && cell >= 0;
    const std::uint16_t attr = grid_->attribute(cell / 2);
    if (attr & kAttrButton) {
        // $8FAC9E/$8FACFD: ohne Treffer bleibt der Übertrag gesetzt, der Skriptstart ($8CD2FD) löscht ihn.
        idle_carry_ = !button_trigger(b);
        if (((attr ^ kStrikeable) & kAttrCross) != 0) return BPress::Continue;
    }
    if (r16(kWramAttackLock) != 0) return BPress::Direction;
    charge_attack(b);
    return BPress::Done;
}

// $8FCE36: der Angriff merkt sich B (+$12 Bit 11) für das Weiterladen und den Angriff beim Loslassen.
void FieldActors::charge_attack(ActorBlock& b) {
    b.set(ActorWord::Flags, b.get(ActorWord::Flags) | kFlagsCharging);
    attack(current_, b);
}

// $8FCE1E: ohne Richtung stehen; nach einer zufälligen Wartezeit die Ruheanimation.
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

// $8FAB9E: Figur mit +$68 Bit 6 vor der Spielerfigur? Dann ihr Gespräch ($8CD232) und false.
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
    // $8FAC7F: Zelle plus Versatz der Karte, verglichen als Byte mit {y0, x0, y1, x1, Skript} je Eintrag.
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

// $8FAC35: Knopfauslöser 16 Pixel vor der Figur (Sprungtabelle $8FC394).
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

// $8FACCF bzw. $8FABEC: Lage und Ebene für das Skript ($2421-$2427).
void FieldActors::note_trigger(std::uint16_t x, std::uint16_t y, std::uint16_t level) {
    w16(kWramTriggerX, x);
    w16(kWramTriggerX + 2, y);
    w16(kWramTriggerX + 4, wrap16((level & 0x30) >> 4));
    w16(kWramTriggerX + 6, wrap16(level & 0x40));
}

// $8FAC62: Trittauslöser; derselbe wie im Bild davor löst nicht neu aus ($2429).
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

// $908124: Eintrag der Aktionstabelle zur Blickrichtung; ein schon laufendes Skript bleibt.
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
    const MoveBounds bounds{r16(kWramBounds), r16(kWramBounds + 2), r16(kWramBounds + 4), r16(kWramBounds + 6)};
    const MoveContext ctx{*grid_, tables_, bounds,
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
            note("Steuerblock ohne Steuerer ($8FA784)");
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
    const auto blocked_by = [&](std::uint16_t address) {
        const ActorBlock o = load(address);
        if (!hits(o)) return false;
        // $8FB4DD: Berührung mit Wirkung nur, wenn eine Seite angreift (+$16 Bit 14/15); ohne Nachbau.
        if ((self.get(ActorWord::Speed) | o.get(ActorWord::Speed)) & kSpeedDash)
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

void FieldActors::follow_camera() {
    std::array<std::array<std::uint16_t, 2>, 2> targets{};
    std::size_t n = 0;
    for (const std::uint16_t a : {r16(kWramControlled), r16(kWramSecondTarget)}) {
        if (a == 0 || !in_chain(wram_, a)) continue;
        targets[n++] = {r16(a + at(ActorWord::X)), r16(a + at(ActorWord::Y))};
    }
    CameraFollow camera;
    camera.x = r16(kWramCamTarget);
    camera.y = r16(kWramCamTarget + 2);
    camera.frac = r16(kWramCamFrac);
    const auto v = camera.step(camera_rules_from_wram(wram_), std::span(targets.data(), n));
    w16(kWramCamTarget, camera.x);
    w16(kWramCamTarget + 2, camera.y);
    w16(kWramCamFrac, camera.frac);
    w16(kWramView, v[0]);
    w16(kWramView + 2, v[1]);
    // $2401-$2407: Ränder des Ausschnitts für Figuren und Auslöser
    w16(script::kCamView, camera.x);
    w16(script::kCamView + 2, wrap16(camera.x + 0x100));
    w16(script::kCamView + 4, camera.y);
    w16(script::kCamView + 6, wrap16(camera.y + 0xE0));
}

std::uint16_t FieldActors::camera_x(Bytes wram) {
    return w(wram, kWramView);
}

std::uint16_t FieldActors::camera_y(Bytes wram) {
    return w(wram, kWramView + 2);
}

std::uint16_t FieldActors::camera_frac(Bytes wram) {
    return w(wram, kWramCamFrac);
}

std::vector<Actor> FieldActors::actors(Bytes wram) {
    std::vector<Actor> out;
    const std::uint16_t prio = w(wram, kWramPrioFlag);
    if (wram.size() < kWramSize) return out;
    // Eine Kette ohne Ende hat run_chain schon als Fehler gemeldet; gezeigt werden höchstens 256 Figuren.
    for (std::uint16_t e = w(wram, kWramChainHead); e != 0 && out.size() < kMaxActors;
         e = w(wram, e + at(ActorWord::Next)))
        out.push_back(actor_from_bytes(wram.subspan(e, ActorBlock::kSize), 0, prio));
    return out;
}

ActorView FieldActors::view(Bytes wram) {
    ActorView v;
    v.scroll_mode = w(wram, kWramScrollMode);
    v.bg1_x = w(wram, kWramBg1);
    v.bg1_y = w(wram, kWramBg1 + 2);
    v.high_threshold = w(wram, kWramHighThreshold);
    v.cam_x = camera_x(wram);
    v.cam_y = camera_y(wram);
    return v;
}

// $8FC5CD-$8FC657: Figuren im HUD, Lage aus dem HUD-Platz der Figur (+$8E zeigt auf Spalte und Zeile), der Junge
// zwei Spalten links davon, der Hund zehn rechts. Sein Bit in $2261 blendet die Figur aus.
std::array<HudFigure, 2> FieldActors::hud_figures(Bytes wram) {
    std::array<HudFigure, 2> out{};
    if (w(wram, script::kMainLoads) == 0 || !(w(wram, kWramHudFlags) & 1)) return out;
    struct Side {
        std::uint16_t figure, hidden_bit;
        int columns;
    };
    constexpr std::array<Side, 2> kSides = {{{kBoy, 2, -2}, {kDog, 1, 10}}};
    for (std::size_t i = 0; i < kSides.size(); ++i) {
        const Side& side = kSides[i];
        if (!in_chain(wram, side.figure) || (w(wram, kWramPartyFlags) & side.hidden_bit)) continue;
        const auto word = [&](ActorWord f) { return w(wram, side.figure + at(f)); };
        const std::size_t slot = word(ActorWord::HudSlot);
        if (slot + 3 >= kRamRecords) continue;
        HudFigure& h = out[i];
        h.visible = true;
        h.metasprite = word(ActorWord::HudSprite) | static_cast<std::uint32_t>(word(ActorWord::HudSpriteBank) & 0xFF)
                                                        << 16;
        h.x = wrap16((w(wram, slot) + side.columns) * 8);
        const std::uint16_t row = wrap16(w(wram, slot + 2) * 8);
        // SEP #$21: 8 Bit abziehen mit gesetztem Übertrag, das obere Byte bleibt.
        h.y = wrap16((row & 0xFF00) | ((row - w(wram, script::kBg3Scroll)) & 0xFF));
        h.attr = static_cast<std::uint8_t>(word(ActorWord::Attributes) | 0x30);
    }
    return out;
}

}  // namespace evermore

#include "scene/effect_script.h"

#include <algorithm>
#include <array>

#include "core/format.h"
#include "menu/ring_lists.h"
#include "scene/charge_glow.h"
#include "scene/color_cycles.h"
#include "scene/effect_ball.h"
#include "scene/field_ring.h"
#include "scene/fight.h"
#include "scene/figure_ram.h"
#include "scene/formula.h"
#include "scene/numbers.h"
#include "scene/party.h"
#include "script/ops.h"
#include "sprite/anim.h"

namespace evermore {
namespace {

using actors::w;
using script::u16;
using script::Vm;

struct SlotRange {
    std::uint16_t first, size, end;
};
constexpr SlotRange kItemSlots = {0x3364, 0x40, 0x3564}, kSpellSlots = {0x3564, 0x76, 0x3914};
// Fields of a slot; the first $10 bytes are an animation block like that of a figure.
constexpr std::uint16_t kFront = 0x06, kBack = 0x09, kAttributes = 0x0C, kScript = 0x12, kCursor = 0x14, kWait = 0x16;
constexpr std::uint16_t kCount = 0x24, kAnimation = 0x26, kCaster = 0x28, kAmount = 0x2A, kListAt = 0x2C, kList = 0x2E;
constexpr std::uint16_t kListEnd = 0x40;
// Only in the longer slots: passes until a ball gives up, and where the script goes on then.
constexpr std::uint16_t kBallTime = 0x54, kBallLost = 0x56, kNoTime = 0xFFFF;
constexpr std::uint8_t kInFront = 0x30;
constexpr std::uint16_t kAnimationDone = 0x0002;

constexpr std::uint32_t kScriptBank = 0x910000, kScripts = 0x9180A6, kPaletteBank = 0x900000, kSoundTable = 0x8C8700;
constexpr std::uint32_t kItemModes = 0xC500EA, kItemScripts = 0xC500F8, kItemAmounts = 0xC50106;

constexpr std::uint8_t kDark = 5;  // at this brightness and below nothing is waited for any more
constexpr std::uint16_t kRingBlocked = 0x0001;
constexpr std::uint16_t kHeld = 0x1000, kUntouchable = 0x0100, kBusy = 0x0100;  // +$10, +$14, +$16
constexpr std::uint16_t kThrowsBack = 0x0010;                                   // +$14
constexpr std::uint16_t kHealColor = 0x7E80, kMostHealed = 999, kBiscuitHp = 100;
constexpr std::uint16_t kStrongerHealing = 0x2262, kStrongerBit = 0x0008;
constexpr std::uint16_t kStatusFlags = 0x9A, kStatusSlots = 0x46;
constexpr std::uint32_t kStatusTable = 0x91AE15;

constexpr std::uint16_t kBlendOn = 0x150E, kBlendAmount = 0x1510, kBlendEnd = 0x1512, kBlendStep = 0x1514;
constexpr std::uint16_t kBlendTargets = 0x65D1;  // a long pointer in four bytes per palette row

// Particles ($91A904): two groups of four waves, their sums are the place of one particle.
constexpr std::uint16_t kParticleCount = 0x1594, kParticleX = 0x1596, kParticleY = 0x1598;
constexpr std::uint16_t kWaveOffset = 0x159A, kWave = 0x159E, kWavePerPass = 0x15AE, kWavePerParticle = 0x15BE;
constexpr unsigned kWaves = 8, kParticleBytes = 26;
constexpr std::uint16_t kAngleMask = 0x01FE;
constexpr std::uint8_t kParticleAttributes = 0x34;  // priority 3, sprite row 2
constexpr int kMostParticles = 128;                 // as many as the screen has sprites

// $90D42B: all rows toward the same 16 colors.
void start_blend(Vm& vm, const ColorBlend& blend) {
    for (std::uint16_t row = 0; row < 8; ++row) {
        vm.w16(u16(kBlendTargets + 4 * row), blend.colors);
        vm.w16(u16(kBlendTargets + 4 * row + 2), kPaletteBank >> 16);
    }
    vm.w16(kBlendAmount, blend.amount);
    vm.w16(kBlendEnd, blend.end);
    vm.w16(kBlendStep, blend.step);
    vm.w16(kBlendOn, vm.r16(kBlendOn) | 1);
}

// An effect stands at its target or flies there: of what an animation can ask for, sounds, random numbers, the blend of
// the background and the flight are left.
class EffectAnimation : public AnimHost {
public:
    EffectAnimation(Vm& vm, const SpriteRom& rom, EffectScriptTick& out) : vm_(vm), rom_(rom), out_(out) {}
    void step(ActorBlock& /*block*/, std::int8_t /*operand*/) override { out_.unsupported = "an effect that moves"; }
    void stop(ActorBlock& /*block*/) override { out_.unsupported = "an effect that stops"; }
    std::uint16_t random(bool carry) override { return vm_.rand(carry); }
    bool sound(std::uint16_t command) override {
        out_.sounds.push_back(command);
        return true;
    }
    bool blend(const ColorBlend& to) override {
        start_blend(vm_, to);
        return true;
    }
    bool fly(ActorBlock& slot) override {
        steer_ball(vm_, rom_, slot, vm_.r16(slot.word(kListAt)));
        SpriteDraw d;
        d.x = u16((ball_x(slot) - FieldActors::camera_x(vm_.mem)) & 0xFFFE);
        d.y = u16((ball_y(slot) - FieldActors::camera_y(vm_.mem)) & 0xFFFE);
        d.attr = static_cast<std::uint8_t>(slot.word(kAttributes) | kInFront);
        d.metasprite = slot.body();
        out_.direct.push_back(d);
        return true;
    }

private:
    Vm& vm_;
    const SpriteRom& rom_;
    EffectScriptTick& out_;
};

class SlotRun {
public:
    SlotRun(Vm& vm, ActorEngine& actors, std::uint16_t slot, std::uint16_t size, EffectScriptTick& out)
        : vm_(vm), actors_(actors), slot_(slot), size_(size), out_(out) {}

    void run() {
        // A script of the original yields after a few commands; the limit is against a broken memory image.
        for (int guard = 0; get(kCursor) != 0; ++guard) {
            if (guard == 64) return stop("an effect script without an end");
            if (!command()) return;
        }
    }

private:
    std::uint16_t get(std::uint16_t field) const { return vm_.r16(u16(slot_ + field)); }
    void set(std::uint16_t field, std::uint16_t v) { vm_.w16(u16(slot_ + field), v); }
    std::uint16_t operand(unsigned n) const { return vm_.rom16(kScriptBank | u16(get(kCursor) + 2 * n)); }
    void next(unsigned operands) { set(kCursor, u16(get(kCursor) + 2 + 2 * operands)); }
    bool dark() const { return vm_.mem[script::kBrightness] <= kDark; }

    template <class F>
    void for_each_target(F&& f) {
        for (std::uint16_t at = kList; at < kListEnd && get(at) != 0; at = u16(at + 2)) f(get(at));
    }
    void change(std::uint16_t figure, ActorWord field, std::uint16_t clear, std::uint16_t set_bits) {
        const std::uint16_t at = u16(figure + w(field));
        vm_.w16(at, u16((vm_.r16(at) & ~clear) | set_bits));
    }
    void stop(const std::string& why) {
        out_.unsupported = why;
        set(kCursor, 0);
    }

    // The animation of the slot: one tick, and a new one.
    ActorBlock block() const {
        ActorBlock b;
        std::copy_n(vm_.mem.begin() + slot_, size_, b.bytes.begin());
        return b;
    }
    void store(const ActorBlock& b) { std::copy_n(b.bytes.begin(), size_, vm_.mem.begin() + slot_); }
    void animate() {
        ActorBlock b = block();
        EffectAnimation host(vm_, actors_.rom(), out_);
        const AnimTick tick = anim_tick(actors_.rom(), b, slot_, &host);
        store(b);
        if (!tick.complete || !tick.outside.empty())
            out_.unsupported =
                evermore::format("animation of an effect: command ${:02X}, {}", tick.stopped_at, tick.outside);
    }
    void start_animation(std::uint16_t entry) {
        ActorBlock b = block();
        b.start_script(action_script(actors_.rom(), entry));
        store(b);
        set(kAnimation, get(kAnimation) & ~kAnimationDone);
    }

    // One command; true: the next one follows in this pass. Its parts give nothing for a command of another part.
    bool command();
    std::optional<bool> slot_command(std::uint16_t code);
    std::optional<bool> color_command(std::uint16_t code);
    std::optional<bool> figure_command(std::uint16_t code);
    std::optional<bool> spell_command(std::uint16_t code);
    void show_animation(std::uint16_t entry);
    bool play_animation();
    bool start_ball();
    bool fly_ball();
    void throw_back();
    bool strike();
    bool wait();
    bool heal();
    void own_row(std::uint16_t palette);
    void own_palettes();
    void cycle_colors();
    void clear_damage();
    void pause_glow();
    void resume_glow();
    void set_particles();
    bool draw_particles();

    Vm& vm_;
    ActorEngine& actors_;
    std::uint16_t slot_, size_;
    EffectScriptTick& out_;
};

bool SlotRun::command() {
    const std::uint16_t code = operand(0);
    std::optional<bool> more = slot_command(code);
    if (!more) more = color_command(code);
    if (!more) more = figure_command(code);
    if (!more) more = spell_command(code);
    if (!more) stop(evermore::format("effect command ${:02X} ($918000)", code));
    return more.value_or(false);
}

// The slot itself: animation, waiting, sound, particles.
std::optional<bool> SlotRun::slot_command(std::uint16_t code) {
    const std::uint16_t p = operand(1);
    switch (code) {
        case 0x00:  // $919B8B
            start_animation(p);
            next(1);
            return true;
        case 0x02:  // $919B42
            show_animation(p);
            next(1);
            return false;
        case 0x0E:  // $91A859: one figure of particles at a time
            if (vm_.r16(kParticlePasses) != 0) return false;
            set_particles();
            next(2 + kParticleBytes / 2);
            return true;
        case 0x10:  // $91A5BF
            for (std::uint16_t at = kWait; at <= kCount; at = u16(at + 2)) set(at, 0);
            next(0);
            return true;
        case 0x20:
            return play_animation();
        case 0x22:  // $919B5C
            set(kCursor, 0);
            return false;
        case 0x28:
            return wait();
        case 0x34:  // $9199D8: one pass goes by in any case
            if (!(vm_.r16(u16(get(kCaster) + w(ActorWord::Speed))) & kBusy)) next(0);
            return false;
        case 0x36:  // $9199EC
            if (const std::uint16_t command = vm_.rom16(kSoundTable + p); !(command & 0x8000))
                out_.sounds.push_back(command);
            next(1);
            return true;
        case 0x3E: {  // $919C1A: any word from the slot on. The Dog Biscuit writes 0 to slot + $15CE; assumption: meant
                      // was the counter $15CE itself.
            const std::uint16_t value = operand(2);
            next(2);
            vm_.w16(u16(slot_ + p), value);
            return true;
        }
        case 0x60:
            return draw_particles();
        default:
            return std::nullopt;
    }
}

// Palettes, color cycles and the glow that must not touch them.
std::optional<bool> SlotRun::color_command(std::uint16_t code) {
    const std::uint16_t p = operand(1);
    switch (code) {
        case 0x12:  // $91C4C5
            actors_.share_palette_row(vm_, 2, p);
            set(kAttributes, 4);
            next(1);
            return true;
        case 0x14:  // $91C4DD
            own_row(p);
            next(1);
            return true;
        case 0x16:  // $91C54A
            own_palettes();
            next(0);
            return false;
        case 0x18:  // $91C49D
            cycle_colors();
            next(3);
            return false;
        case 0x1A:  // $91C539
            vm_.w16(u16(kCycleSpeed + kSpriteCycles + (get(kAttributes) & 0x0E)), 0);
            next(0);
            return true;
        case 0x1C:  // $919F33
            start_blend(vm_, {operand(1), operand(2), operand(3), operand(4)});
            next(4);
            return false;
        case 0x42:  // $91AC38
            pause_glow();
            next(0);
            return true;
        case 0x44:  // $91AC64
            resume_glow();
            next(0);
            return true;
        default:
            return std::nullopt;
    }
}

// What happens to the targets.
std::optional<bool> SlotRun::figure_command(std::uint16_t code) {
    switch (code) {
        case 0x2C:  // $919E48
        case 0x2E:
            for_each_target([&](std::uint16_t f) { change(f, ActorWord::State, kHeld, code == 0x2C ? kHeld : 0); });
            next(0);
            return true;
        case 0x3C:  // $91ACB8
            for_each_target([this](std::uint16_t f) { remove_status_effects(vm_, f); });
            next(1);
            return true;
        case 0x48:  // $919E66
            clear_damage();
            next(0);
            return true;
        case 0x4C:  // $919D91
            for_each_target([this](std::uint16_t f) { change(f, ActorWord::Flags14, 0xF000, 0); });
            next(0);
            return true;
        case 0x76:  // $91A048: the boy cannot open a ring
        case 0x78:  // $91A060
            if (get(kCaster) == script::kBoyEntity)
                vm_.w16(kRingRequest, u16((vm_.r16(kRingRequest) & ~kRingBlocked) | (code == 0x76 ? kRingBlocked : 0)));
            next(0);
            return true;
        case 0x8A:
            return heal();
        case 0xA4:  // $919D7A
            heal_figure(vm_, script::kDogEntity, kBiscuitHp);
            out_.hp_changed.push_back(script::kDogEntity);
            next(0);
            return true;
        default:
            return std::nullopt;
    }
}

// Formulas (scene/formula).
std::optional<bool> SlotRun::spell_command(std::uint16_t code) {
    switch (code) {
        case 0x04:
            return start_ball();
        case 0x06:  // $919B27
            set(kBallTime, operand(1));
            set(kBallLost, operand(2));
            next(2);
            return true;
        case 0x1E:
            return strike();
        case 0x24:  // $919B58
            release_ball(vm_, block());
            set(kAnimation, 0);
            set(kCursor, 0);
            return false;
        case 0x4A: {  // $919DFA: the next commands only for these levels of a formula
            const std::uint16_t level = vm_.r16(u16(kFormulaLevels + operand(1)));
            if (level < operand(2) || level > operand(3))
                set(kCursor, operand(4));
            else
                next(4);
            return true;
        }
        case 0x52:
            throw_back();
            next(0);
            return true;
        case 0x5C:
            return fly_ball();
        default:
            return std::nullopt;
    }
}

// $9197BD: a new animation without a picture yet; it plays at the first target.
void SlotRun::show_animation(std::uint16_t entry) {
    if (entry != 0xFFFF) start_animation(entry);
    set(kAnimation, get(kAnimation) & ~kAnimationDone);
    for (std::uint16_t at = kFront; at <= kAttributes; at = u16(at + 2)) set(at, 0);
    set(kListAt, u16(slot_ + kList));
}

// $919A94
bool SlotRun::start_ball() {
    const BallLaunch launch{get(kCaster), get(kList), operand(1), operand(3), operand(2)};
    if (operand(4) != 0) return stop("a ball whose angle is steered by its change ($919A94)"), false;
    set(kBallTime, kNoTime);
    show_animation(operand(5));
    next(5);
    ActorBlock b = block();
    if (!launch_ball(vm_, actors_.rom(), b, launch)) return stop("no free controller for a ball ($8EDF85)"), false;
    store(b);
    return false;
}

// $919B62
bool SlotRun::fly_ball() {
    if (ball_arrived(vm_, block(), vm_.r16(get(kListAt)))) {
        next(0);
        return false;
    }
    if (const std::uint16_t left = get(kBallTime); !(left & 0x8000)) {
        set(kBallTime, u16(left - 1));
        if (left == 1) {
            set(kCursor, get(kBallLost));
            return false;
        }
    }
    animate();
    return false;
}

// $919C3E: the caster takes the place of every target that throws the spell back; if that makes two, the caster is the
// only target. Nobody throws a spell of the boy back.
void SlotRun::throw_back() {
    const std::uint16_t caster = get(kCaster);
    if (caster == script::kBoyEntity) return;
    int thrown = 0;
    for (std::uint16_t at = kList; at < kListEnd && get(at) != 0; at = u16(at + 2)) {
        const std::uint16_t figure = get(at);
        if (!(vm_.r16(u16(figure + w(ActorWord::Flags14))) & kThrowsBack)) continue;
        change(figure, ActorWord::State, kHeld, 0);
        set(at, caster);
        ++thrown;
    }
    if (thrown != 2) return;
    set(kList, caster);
    set(kList + 2, 0);
}

// $919C86
bool SlotRun::strike() {
    const std::uint16_t strength = get(kAmount);
    const std::uint16_t caster = get(kCaster);
    std::uint16_t sum = 0;
    const FieldActors& figures = actors_.figure_pass();
    Fight fight(vm_.mem, actors_.rom(), figures.combat_rom(), figures.damage_cheat());
    for_each_target([&](std::uint16_t f) { sum = u16(sum + fight.enchant(f, strength, caster)); });
    set(kAmount, sum);
    next(0);
    return false;
}

// $919BAA: a tick of the animation and its pictures at every target. Ends with the animation, or after +$24 passes if
// the first operand is set. The second one leaves out the offset the figure's own animation gives.
bool SlotRun::play_animation() {
    const bool counted = operand(1) != 0, plain = operand(2) != 0;
    animate();
    bool done = counted ? get(kCount) == 0 : (get(kAnimation) & kAnimationDone) != 0;
    if (!done) {
        if (counted) set(kCount, u16(get(kCount) - 1));
        const ActorBlock pictures = block();
        const auto picture = [&pictures](std::uint16_t at) {
            return std::uint32_t{pictures.word(at)} | std::uint32_t{pictures.bytes[at + 2u]} << 16;
        };
        const std::uint16_t prio = vm_.r16(actors::kPrioFlag);
        for_each_target([&](std::uint16_t f) {
            const Actor a = actor_from_bytes(vm_.mem, f, prio);
            if (!a.visible) return;
            ShotSprite s;
            // ponytail: the sort key counts from the figure's line, also on maps where figures of level 0 follow BG1.
            s.x = u16(a.x + (plain ? 0 : vm_.r16(u16(f + w(ActorWord::Field42)))));
            s.y = a.y;
            // $8FC7C5: the height goes up in 16ths; the original's way to negate it is one line off.
            const std::uint16_t height = vm_.r16(u16(f + w(ActorWord::Height)));
            s.shown_y =
                u16(a.y + ((height ^ 0x7FFF) >> 4) - 0x0800 + (plain ? 0 : vm_.r16(u16(f + w(ActorWord::Field44)))));
            s.level = a.level;
            s.attributes = get(kAttributes);
            // $9081F0: the second picture lies one step behind the figure.
            if (get(kFront) != 0) {
                s.sprite = picture(kFront);
                out_.sprites.push_back(s);
            }
            if (pictures.word(kBack) != 0) {
                s.sprite = picture(kBack);
                s.y = u16(s.y - 1);
                out_.sprites.push_back(s);
            }
        });
        done = dark();
    }
    if (done) next(2);
    return done;
}

// $919F7D
bool SlotRun::wait() {
    const std::uint16_t left = u16(get(kWait) - 1);
    const bool over = dark() || (left & 0x8000) != 0;
    set(kWait, over ? 0 : left);
    if (over) next(0);
    return false;
}

// $919DAF, $8FC02F
bool SlotRun::heal() {
    std::uint16_t amount = get(kAmount), sum = 0;
    if (vm_.r16(kStrongerHealing) & kStrongerBit) amount = u16(amount + amount / 4);
    const std::uint16_t given = cmp_negative(amount, kMostHealed) ? amount : kMostHealed;
    for_each_target([&](std::uint16_t f) {
        show_number(vm_.mem, given, kHealColor, f);
        heal_figure(vm_, f, given);
        out_.hp_changed.push_back(f);
        sum = u16(sum + amount);
    });
    set(kAmount, sum);
    next(0);
    return false;
}

// Boy and dog have rows of their own; any other figure moves to the shared row 2.
void SlotRun::own_row(std::uint16_t palette) {
    const std::uint16_t first = get(kList);
    std::uint8_t attributes = 4;
    if (first >= script::kBoyEntity) {
        const int row = first == script::kBoyEntity ? 6 : 7;
        attributes = static_cast<std::uint8_t>(2 * row);
        vm_.w16(u16(actors::kPalCache + attributes), palette);
        actors_.load_palette(vm_, row, palette);
    } else {
        actors_.share_palette_row(vm_, 2, palette);
    }
    set(kAttributes, attributes);
    for_each_target([&](std::uint16_t f) {  // $90CE38
        vm_.mem[u16(f + w(ActorWord::Attributes))] = attributes;
        vm_.mem[u16(f + w(ActorWord::Palette))] = attributes;
    });
}

// $90CDFF for every target: back to its own row, which boy and dog load again.
void SlotRun::own_palettes() {
    for_each_target([this](std::uint16_t f) {
        const std::uint8_t own = vm_.mem[u16(f + w(ActorWord::Palette) + 1u)];
        vm_.mem[u16(f + w(ActorWord::Attributes))] = own;
        vm_.mem[u16(f + w(ActorWord::Palette))] = own;
        if (f == script::kBoyEntity || f == script::kDogEntity) restore_party_palette(vm_, actors_, f);
    });
}

// $90D529: a cycle on the sprite row of the slot.
void SlotRun::cycle_colors() {
    ColorCycles cycles = load_sprite_cycles(vm_);
    const int place = static_cast<int>(kSpriteCycles) + (get(kAttributes) & 0x0E);
    register_cycle_at(cycles, place,
                      {static_cast<std::uint8_t>(place * 8 + operand(1)), 0, static_cast<std::uint8_t>(operand(2)), 0,
                       static_cast<std::int8_t>(operand(3))});
    store_sprite_cycles(vm_, cycles);
}

// Switches +$14 bit 8, so at the start and at the end of a script, and forgets the damage that is still to come.
void SlotRun::clear_damage() {
    for_each_target([this](std::uint16_t f) {
        const std::uint16_t at = u16(f + w(ActorWord::Flags14));
        vm_.w16(at, vm_.r16(at) ^ kUntouchable);
        heal_figure(vm_, f, 0);
        out_.hp_changed.push_back(f);
    });
}

void SlotRun::pause_glow() {
    vm_.w16(kChargeGlowPaused, 1);
    for_each_target([this](std::uint16_t f) {
        if (f == script::kBoyEntity || f == script::kDogEntity) vm_.w16(u16(f + kStatusFlags), 0);
    });
}

// +$9A of boy and dog again from their status effects.
void SlotRun::resume_glow() {
    vm_.w16(kChargeGlowPaused, 0);
    for (const std::uint16_t f : {script::kBoyEntity, script::kDogEntity}) {
        std::uint16_t flags = 0;
        for (int i = 0; i < 4; ++i) {
            const std::uint16_t at = u16(kStatusSlots + 6 * i);
            const std::uint16_t effect = vm_.r16(u16(f + at));
            if (effect != 0xFFFF) flags |= vm_.rom16(kStatusTable + (effect & 0x7FFFu));
        }
        vm_.w16(u16(f + kStatusFlags), flags);
    }
}

// $91A860: passes, particles and 26 bytes of angles, each counting twice.
void SlotRun::set_particles() {
    vm_.w16(kParticlePasses, operand(1));
    vm_.w16(kParticleCount, operand(2));
    for (unsigned i = 0; i < kParticleBytes; ++i) {
        const std::uint16_t both = operand(3 + i / 2);
        vm_.w16(u16(kWaveOffset + 2 * i), u16(2 * (i % 2 == 0 ? both & 0xFF : both >> 8)));
    }
}

// $91A895: around the first target, or around the middle of the screen if the first operand is set.
bool SlotRun::draw_particles() {
    if (dark() || vm_.r16(kParticlePasses) == 0) {
        vm_.w16(kParticlePasses, 0);
        next(3);
        return true;
    }
    animate();
    if (operand(1) != 0) {
        vm_.w16(kParticleX, 0x80);
        vm_.w16(kParticleY, 0x70);
    } else {
        const std::uint16_t f = get(kList);
        const auto at = [&](ActorWord field) { return vm_.r16(u16(f + w(field))); };
        const int height = ((at(ActorWord::Height) ^ 0x7FFF) >> 4) - 0x0800;
        vm_.w16(kParticleX,
                u16(at(ActorWord::X) + at(ActorWord::Field42) - FieldActors::camera_x(vm_.mem) + operand(2)));
        vm_.w16(kParticleY,
                u16(at(ActorWord::Y) + at(ActorWord::Field44) + height - FieldActors::camera_y(vm_.mem) + operand(3)));
    }
    if (block().word(kFront + 1) == 0) return false;  // without a picture the passes do not count either
    vm_.w16(kParticlePasses, u16(vm_.r16(kParticlePasses) - 1));

    std::array<std::uint16_t, kWaves> angle{};
    for (unsigned i = 0; i < kWaves; ++i) angle[i] = vm_.r16(u16(kWave + 2 * i));
    const auto sine = [this](int at) {
        return actors_.rom().word(0x8088A3u + (static_cast<unsigned>(at) & kAngleMask));
    };
    // $91A9B3: the sum of eight sines is turned into an unsigned number, divided and moved back.
    const auto place = [&](unsigned first, std::uint16_t offset, std::uint16_t middle) {
        unsigned sum = 0;
        for (unsigned i = first; i < first + kWaves / 2; ++i) sum += sine(angle[i]) + sine(angle[i] + offset);
        return u16(((sum ^ 0x8000u) & 0xFFFFu) / 8 + middle - 0x1000u);
    };
    const int count = std::min<int>(vm_.r16(kParticleCount), kMostParticles);
    for (int n = 0; n < count; ++n) {
        for (unsigned i = 0; i < kWaves; ++i)
            angle[i] = (angle[i] + vm_.r16(u16(kWavePerParticle + 2 * i))) & kAngleMask;
        SpriteDraw d;
        d.x = place(0, vm_.r16(kWaveOffset), vm_.r16(kParticleX));
        d.y = place(kWaves / 2, vm_.r16(kWaveOffset + 2), vm_.r16(kParticleY));
        d.attr = kParticleAttributes;
        d.metasprite = block().body();
        out_.direct.push_back(d);
    }
    for (unsigned i = 0; i < kWaves; ++i) {
        const std::uint16_t at = u16(kWave + 2 * i);
        vm_.w16(at, (vm_.r16(at) + vm_.r16(u16(kWavePerPass + 2 * i))) & kAngleMask);
    }
    return false;
}

std::uint16_t first_free(Bytes wram, const SlotRange& slots) {
    for (std::uint16_t s = slots.first; s < slots.end; s = u16(s + slots.size))
        if (peek_u16(wram, s + kCursor) == 0) return s;
    return 0;
}

void start_effect(Vm& vm, std::uint16_t slot, const SpellEffect& spell, const std::vector<std::uint16_t>& targets) {
    std::uint16_t end = u16(slot + kList);
    for (const std::uint16_t target : targets) {
        vm.w16(end, target);
        end = u16(end + 2);
    }
    vm.w16(end, 0);
    vm.w16(u16(slot + kAmount), spell.strength);
    vm.w16(u16(slot + kCaster), spell.caster);
    const std::uint16_t script = vm.rom16(kScripts + spell.script);
    vm.w16(u16(slot + kScript), script);
    vm.w16(u16(slot + kCursor), script);
}

}  // namespace

std::optional<ItemUse> item_use(Bytes rom, std::uint16_t item) {
    constexpr std::uint16_t kDogBiscuit = 3, kEssence = 5;
    if (item > kDogBiscuit && item != kEssence) return std::nullopt;
    const auto entry = [&](std::uint32_t table) { return peek_u16(rom, hirom_to_file(table + 2u * item)); };
    return ItemUse{item, entry(kItemModes), entry(kItemScripts), entry(kItemAmounts)};
}

void clear_effect_scripts(evermore::span<std::uint8_t> wram) {
    for (const SlotRange& slots : {kItemSlots, kSpellSlots})
        for (std::uint16_t s = slots.first; s < slots.end; s = u16(s + slots.size)) write_u16(wram, s + kCursor, 0);
    // Not in the original, where a ball that a new map ends keeps its controller for good.
    clear_balls(wram);
}

std::uint16_t free_effect_slot(Bytes wram) {
    return first_free(wram, kItemSlots);
}

std::uint16_t free_spell_slot(Bytes wram) {
    return first_free(wram, kSpellSlots);
}

std::size_t start_spell_effects(Vm& vm, const SpellEffect& spell, const std::vector<std::uint16_t>& targets) {
    if (targets.empty()) return 0;
    const std::uint16_t first = free_spell_slot(vm.mem);
    start_effect(vm, first, spell, targets);
    std::uint16_t listed = u16(first + kList);
    std::size_t started = 1;
    for (; started < targets.size(); ++started) {
        const std::uint16_t slot = free_spell_slot(vm.mem);
        if (slot == 0) break;
        start_effect(vm, slot, spell, {targets[started]});
        listed = u16(listed + 2);
        vm.w16(listed, 0);
    }
    return started;
}

void start_shared_effect(Vm& vm, const SpellEffect& spell, const std::vector<std::uint16_t>& targets) {
    start_effect(vm, free_effect_slot(vm.mem), spell, targets);
}

void start_item_effect(Vm& vm, const ItemUse& use, std::uint16_t caster, std::uint16_t target) {
    const std::uint16_t slot = free_effect_slot(vm.mem);
    if (slot == 0) return;
    --vm.mem[menu::kItemCounts + use.item];
    start_effect(vm, slot, {use.script, caster, use.amount}, {target});
}

EffectScriptTick tick_effect_scripts(Vm& vm, ActorEngine& actors) {
    EffectScriptTick out;
    for (const SlotRange& slots : {kItemSlots, kSpellSlots})
        for (std::uint16_t s = slots.first; s < slots.end; s = u16(s + slots.size))
            SlotRun(vm, actors, s, slots.size, out).run();
    return out;
}

void tick_effect_colors(Vm& vm, ActorEngine& actors, Field& field) {
    const ColorCycles before = load_sprite_cycles(vm);
    const bool cycling = std::any_of(before.begin(), before.end(), [](const auto& s) { return s.speed != 0; });
    if (cycling) {
        std::array<std::uint16_t, 256> palette{};
        for (std::size_t i = 0; i < palette.size(); ++i)
            palette[i] = vm.r16(script::kPaletteBuffer + 2 * static_cast<std::uint32_t>(i));
        std::array<std::uint16_t, 256> colors = palette;
        ColorCycles cycles = before;
        tick_cycles(cycles, palette, colors);
        store_sprite_cycles(vm, cycles);
        for (std::size_t i = 0; i < cycles.size(); ++i) {
            const Field::CycleSlot& s = cycles[i];
            if (s.speed == 0 || before[i].counter != 1) continue;
            const std::size_t end = std::min<std::size_t>(std::size_t{s.first} + s.a + s.b, colors.size());
            actors.queue_colors({s.first, {colors.data() + s.first, colors.data() + end}});
        }
    }
    if (!(vm.r16(kBlendOn) & 1)) return;
    const std::uint16_t amount = vm.r16(kBlendAmount), end = vm.r16(kBlendEnd), step = vm.r16(kBlendStep);
    script::ScriptHost::ColorFade fade;
    fade.factor = amount;
    for (std::size_t i = 16; i < 128; ++i) {
        const std::uint32_t row = kBlendTargets + 4 * static_cast<std::uint32_t>(i / 16);
        fade.target = vm.rom16(std::uint32_t{vm.r16(row + 2)} << 16 | u16(vm.r16(row) + 2 * (i % 16)));
        field.colors[i] = script::fade_color(field.palette[i], fade);
    }
    if (amount == end)
        vm.w16(kBlendOn, vm.r16(kBlendOn) & 0xFFFE);
    else
        vm.w16(kBlendAmount, u16(amount > end ? amount - step : amount + step));
}

}  // namespace evermore

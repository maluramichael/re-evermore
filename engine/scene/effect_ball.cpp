#include "scene/effect_ball.h"

#include "core/bytes.h"
#include "scene/actors.h"
#include "scene/effects.h"

namespace evermore {
namespace {

using actors::w;
using script::u16;
using script::Vm;

// Words of the slot.
constexpr std::size_t kSpeed = 0x40, kSwing = 0x42, kDirection = 0x44, kAim = 0x46, kX = 0x48, kY = 0x4A;
constexpr std::size_t kController = 0x4C;

// Words of a controller. A third gain for the change of the angle (+$04) is 0 in every script that is built.
constexpr std::uint16_t kFirst = 0x3294, kSize = 0x1A, kEnd = 0x3364;
constexpr std::uint16_t kAngleGain = 0x00, kSumGain = 0x02, kChangeGain = 0x04, kNow = 0x06, kNext = 0x0A,
                        kWanted = 0x0C;
constexpr std::uint16_t kResult = 0x0E, kError = 0x10, kLastError = 0x12, kSum = 0x14, kPush = 0x16, kUsed = 0x18;

// The multiplier of the console takes two bytes: the high byte of the error is mixed into the gain.
std::uint16_t scaled(std::uint16_t error, std::uint16_t gain) {
    const std::uint16_t size = abs16(error);
    const unsigned product = ((gain | size >> 8) & 0xFFu) * (size & 0xFFu);
    return negative16(error) ? wrap16(-static_cast<int>(product)) : static_cast<std::uint16_t>(product);
}

std::uint16_t swing_back(Vm& vm, std::uint16_t controller, std::uint16_t swing) {  // $8EDFB2
    const auto get = [&](std::uint16_t field) { return vm.r16(u16(controller + field)); };
    const auto set = [&](std::uint16_t field, std::uint16_t v) { vm.w16(u16(controller + field), v); };
    set(kNow, swing);
    set(kWanted, 0);
    const std::uint16_t result = get(kNext), error = wrap16(-static_cast<int>(swing)), sum = get(kSum);
    const std::uint16_t push = u16(scaled(error, get(kAngleGain)) + sum);
    set(kResult, result);
    set(kError, error);
    set(kSum, u16(sum + scaled(error, get(kSumGain))));
    set(kPush, push);
    set(kNext, u16(result + static_cast<std::int8_t>(push >> 8)));
    return result;
}

std::uint16_t direction_to(const SpriteRom& rom, const ActorBlock& slot, std::uint16_t x, std::uint16_t y) {
    std::uint16_t adx = 0, ady = 0;
    return aim_direction(rom, static_cast<std::int16_t>(x - slot.word(kX)),
                         static_cast<std::int16_t>(y - slot.word(kY)), adx, ady);
}

// $919851: the height goes up in 16ths.
std::uint16_t middle_y(const Vm& vm, std::uint16_t figure) {
    return u16(((vm.r16(u16(figure + w(ActorWord::Height))) ^ 0x7FFF) >> 4) - 0x0800 +
               vm.r16(u16(figure + w(ActorWord::Y))));
}

}  // namespace

void clear_balls(evermore::span<std::uint8_t> wram) {
    for (std::uint16_t c = kFirst; c < kEnd; c = u16(c + kSize)) write_u16(wram, c + kUsed, 0);
}

bool launch_ball(Vm& vm, const SpriteRom& rom, ActorBlock& slot, const BallLaunch& launch, std::uint16_t caster,
                 std::uint16_t target) {
    std::uint16_t controller = kFirst;
    while (controller < kEnd && (vm.r16(u16(controller + kUsed)) & 1)) controller = u16(controller + kSize);
    if (controller >= kEnd) return false;

    const std::uint16_t swing = wrap16(((vm.rand(false) & 0xFF) ^ 0x80) - 0x80);  // the low byte with its sign
    slot.set_word(kSpeed, launch.speed);
    slot.set_word(kX, vm.r16(u16(caster + w(ActorWord::X))));
    slot.set_word(kY, vm.r16(u16(caster + w(ActorWord::Y))));
    slot.set_word(kSwing, swing);
    slot.set_word(
        kAim, direction_to(rom, slot, vm.r16(u16(target + w(ActorWord::X))), vm.r16(u16(target + w(ActorWord::Y)))));
    slot.set_word(kDirection, u16(swing + slot.word(kAim)));
    slot.set_word(kController, controller);

    const auto set = [&](std::uint16_t field, std::uint16_t v) { vm.w16(u16(controller + field), v); };
    set(kAngleGain, launch.angle_gain);
    set(kSumGain, launch.sum_gain);
    set(kChangeGain, 0);
    set(0x08, swing);
    set(kNext, swing);
    set(kLastError, 0);
    set(kSum, 0);
    set(kUsed, 1);
    return true;
}

void steer_ball(Vm& vm, const SpriteRom& rom, ActorBlock& slot, std::uint16_t target) {
    const std::uint16_t swing = swing_back(vm, slot.word(kController), slot.word(kSwing));
    slot.set_word(kSwing, swing);
    slot.set_word(kDirection, u16(swing + slot.word(kAim)));  // still the aim of the last pass
    slot.set_word(kAim, direction_to(rom, slot, vm.r16(u16(target + w(ActorWord::X))), middle_y(vm, target)));
    const Velocity v = aimed_velocity(rom, slot.word(kDirection), slot.word(kSpeed));
    slot.set_word(kX, u16(slot.word(kX) + v.x));
    slot.set_word(kY, u16(slot.word(kY) + v.y));
}

// $9197E5: from 8 pixels left to 7 right of the target, from 16 above to 15 below. A borrow of the first subtraction
// goes into the second one.
bool ball_arrived(const Vm& vm, const ActorBlock& slot, std::uint16_t target) {
    const auto within = [](std::uint16_t to, std::uint16_t from, int reach) {
        const int gap = to - from + reach - (to < from ? 1 : 0);
        return (gap & 0x7FFF) < 2 * reach;
    };
    return within(vm.r16(u16(target + w(ActorWord::X))), slot.word(kX), 8) &&
           within(middle_y(vm, target), slot.word(kY), 16);
}

void release_ball(Vm& vm, const ActorBlock& slot) {
    vm.w16(u16(slot.word(kController) + kUsed), 0);
}

std::uint16_t ball_x(const ActorBlock& slot) {
    return slot.word(kX);
}
std::uint16_t ball_y(const ActorBlock& slot) {
    return slot.word(kY);
}

}  // namespace evermore

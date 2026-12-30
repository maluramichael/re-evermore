#include "sprite/segments.h"

#include <algorithm>

#include "core/bytes.h"

namespace evermore::segments {
namespace {

constexpr std::size_t kCount = 0x02;
// Offsets in a segment.
constexpr std::size_t kPicture = 0x00, kPictureBank = 0x02, kOrder = 0x03;
struct Axis {
    std::size_t steps, place, speed, target;  // place: fraction, then whole pixels
};
constexpr Axis kX{0x04, 0x06, 0x0A, 0x0C}, kY{0x05, 0x08, 0x0B, 0x0D};

// Factors per number of steps left (1/256 of a pixel): for the way still to go and for the speed so far.
constexpr std::uint32_t kPull = 0x8FCAAD, kDrift = 0x8FC9E5;
constexpr std::uint8_t kLastSteps = 3;  // fewer: the segment is put on its target

std::size_t segment(std::size_t n) {
    return kHeader + n * kSegmentSize;
}

std::size_t count_of(evermore::span<const std::uint8_t> slot) {
    return std::min<std::size_t>(peek_u16(slot, kCount), kMaxSegments);
}

// The original multiplies with the PPU (16 by 8 bit, signed) and takes the upper 16 of the 24 bits.
std::uint16_t scaled(std::uint16_t factor, std::uint8_t value) {
    const int product = static_cast<std::int16_t>(factor) * static_cast<std::int8_t>(value);
    return static_cast<std::uint16_t>(static_cast<std::uint32_t>(product) >> 8);
}

void advance_axis(evermore::span<std::uint8_t> s, const Axis& a, const SpriteRom& rom) {
    std::uint8_t& steps = s[a.steps];
    std::uint8_t& pixel = s[a.place + 1];
    if (steps < kLastSteps) {
        pixel = s[a.target];
        s[a.place] = 0;
        s[a.speed] = 0;
        return;
    }
    --steps;
    const auto row = static_cast<std::uint8_t>(2 * steps);  // ASL of a byte
    const auto way = static_cast<std::uint8_t>(s[a.target] - pixel);
    const auto step =
        static_cast<std::uint16_t>(scaled(rom.word(kPull + row), way) + scaled(rom.word(kDrift + row), s[a.speed]));
    write_u16(s, a.place, static_cast<std::uint16_t>(peek_u16(s, a.place) + step));
    s[a.speed] = static_cast<std::uint8_t>(((step >> 3) + 1) >> 1);
}

}  // namespace

evermore::span<std::uint8_t> slot_at(evermore::span<std::uint8_t> wram, std::uint16_t address) {
    const bool slot = address >= kSlotFirst && address < kSlotEnd && (address - kSlotFirst) % kSlotSize == 0;
    if (!slot || wram.size() < kSlotEnd) return {};
    return wram.subspan(address, kSlotSize);
}

std::uint16_t take(evermore::span<std::uint8_t> wram, std::uint16_t figure) {
    for (std::uint16_t at = kSlotFirst; at < kSlotEnd; at = static_cast<std::uint16_t>(at + kSlotSize)) {
        if (peek_u16(wram, at) != 0) continue;
        std::fill_n(wram.begin() + at, kSlotSize, std::uint8_t{0});
        write_u16(wram, at, figure);
        return at;
    }
    return 0;
}

std::vector<Segment> segments_at(evermore::span<const std::uint8_t> wram, std::uint16_t address) {
    std::vector<Segment> out;
    if (address < kSlotFirst || address >= kSlotEnd || wram.size() < std::size_t{address} + kSlotSize) return out;
    const auto slot = wram.subspan(address, kSlotSize);
    for (std::size_t n = 0; n < count_of(slot); ++n) {
        const auto s = slot.subspan(segment(n), kSegmentSize);
        out.push_back({peek_u24(s, kPicture),
                       static_cast<std::int8_t>(s[kOrder]),
                       {static_cast<std::int8_t>(s[kX.place + 1]), static_cast<std::int8_t>(s[kY.place + 1])}});
    }
    return out;
}

void set_count(evermore::span<std::uint8_t> slot, std::size_t count) {
    write_u16(slot, kCount, static_cast<std::uint16_t>(count));
}

void set_picture(evermore::span<std::uint8_t> slot, std::size_t n, std::uint32_t picture) {
    write_u16(slot, segment(n) + kPicture, static_cast<std::uint16_t>(picture));
    slot[segment(n) + kPictureBank] = static_cast<std::uint8_t>(picture >> 16);
}

bool send(evermore::span<std::uint8_t> slot, const Order& o) {
    if (o.at + kSegmentSize > slot.size()) return false;
    const auto s = slot.subspan(o.at, kSegmentSize);
    s[kOrder] = static_cast<std::uint8_t>(o.order);
    s[kX.steps] = o.steps_x;
    s[kY.steps] = o.steps_y;
    s[kX.target] = static_cast<std::uint8_t>(o.to.x);
    s[kY.target] = static_cast<std::uint8_t>(o.to.y);
    return true;
}

Place advance(evermore::span<std::uint8_t> slot, const SpriteRom& rom) {
    for (std::size_t n = 0; n < count_of(slot); ++n) {
        const auto s = slot.subspan(segment(n), kSegmentSize);
        advance_axis(s, kX, rom);
        advance_axis(s, kY, rom);
    }
    const auto head = slot.subspan(segment(0), kSegmentSize);
    return {static_cast<std::int8_t>(head[kX.place + 1]), static_cast<std::int8_t>(head[kY.place + 1])};
}

}  // namespace evermore::segments

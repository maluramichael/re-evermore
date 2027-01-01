#include "scene/field_target.h"

#include <algorithm>

#include "scene/actors.h"
#include "scene/pad.h"
#include "text/language.h"

namespace evermore {
namespace {

constexpr std::uint16_t kArrowAnimation = 0x5D72, kArrowBlock = 0x087A;
constexpr std::uint8_t kArrowAttr = 0x36;  // Priority 3, OBJ row 3
constexpr int kAboveFigure = 0x18;
constexpr std::size_t kMode = 0x05AD, kChosenTarget = 0x1451, kChosenStats = 0x1453;
constexpr int kLeftMargin = -8, kRightEdge = 0x108, kBottomEdge = 0xF8;
constexpr std::uint32_t kStatsBank = 0x8E0000;
constexpr std::size_t kNameLimit = 64;
constexpr std::uint32_t kAllText = 0xC51F70;  // "Multiple"
constexpr std::uint16_t kOneOnly = 0x0002, kNearestOnly = 0x2000;
constexpr std::size_t kMostTargets = 8, kNearest = 3;

std::uint16_t field(Bytes wram, std::uint16_t figure, ActorWord w) {
    return peek_u16(wram, figure + actors::w(w));
}

int relative(Bytes wram, std::uint16_t figure, ActorWord w, std::uint16_t camera) {
    return static_cast<std::int16_t>(field(wram, figure, w) - camera);
}

bool on_screen(Bytes wram, std::uint16_t figure, WideLayout layout) {
    const int x = relative(wram, figure, ActorWord::X, FieldActors::camera_x(wram));
    const int y = relative(wram, figure, ActorWord::Y, FieldActors::camera_y(wram));
    if (x >= kLeftMargin && x < kRightEdge && y >= kLeftMargin && y < kBottomEdge) return true;
    if (x < -layout.left || x >= kSnesWidth + layout.right || y < 0 || y >= kSnesHeight) return false;
    const Actor actor = actor_from_bytes(wram, figure, peek_u16(wram, actors::kPrioFlag));
    return actor.visible && (actor.draw_kind == 0 || actor.draw_kind == kDrawSegments);
}

// $8C89F6. Mode bit $4000 (kind of the record) and the record bit asked with $0020 are left out: no built entry has
// them.
bool targetable(Bytes wram, std::uint16_t figure, std::uint16_t mode, WideLayout layout) {
    constexpr std::uint16_t kGone = 0x4000, kOther = 0x0002, kParty = 0x0004, kHeld = 0x1000;
    if (!(mode & 0x0004) && !on_screen(wram, figure, layout)) return false;
    const std::uint16_t state = field(wram, figure, ActorWord::State);
    if (mode & 0x0C00) {
        if (figure != ((mode & 0x0800) ? actors::kBoy : actors::kDog)) return false;
    } else {
        const int kind = (state & kOther) ? 0x0020 : (state & kParty) ? 0x0008 : 0x0010;
        if ((state & kGone) || !(mode & kind)) return false;
    }
    if (field(wram, figure, ActorWord::Hp) == 0) {
        if (!(mode & 0x1080)) return false;
    } else if (mode & 0x1000) {
        return false;
    }
    return !(state & kHeld) || (mode & 0x0040);
}

// $8C8BD8: the square of the way to the boy, halved, with multipliers of one byte.
std::uint32_t distance(Bytes wram, std::uint16_t figure, bool wide) {
    const auto square = [&](ActorWord w) {
        const std::uint16_t way = abs16(wrap16(field(wram, figure, w) - field(wram, actors::kBoy, w)));
        const std::uint32_t side = wide ? way : (way | way >> 8) & 0xFFu;
        return wide ? side * side : side * side / 2;
    };
    return square(ActorWord::X) + square(ActorWord::Y);
}

// The name at an address of the ROM or of the RAM, with its 0.
std::vector<std::uint8_t> name_at(Bytes from, std::size_t at) {
    std::vector<std::uint8_t> out;
    for (; at < from.size() && out.size() < kNameLimit && from[at] != 0; ++at) out.push_back(from[at]);
    out.push_back(0);
    return out;
}

}  // namespace

std::vector<std::uint16_t> FieldTarget::candidates(Bytes wram) const {
    std::vector<std::uint16_t> out;
    // Waiting actors in the side strips are display only. Targeting must not activate their AI.
    std::uint16_t figure = peek_u16(wram, actors::kChain);
    for (int guard = 0; figure != 0 && guard < actors::kNpcCount + 2; ++guard) {
        if (targetable(wram, figure, mode_, layout_)) out.push_back(figure);
        figure = field(wram, figure, ActorWord::Next);
    }
    return out;
}

bool FieldTarget::start(evermore::span<std::uint8_t> wram, std::uint16_t mode, std::uint16_t first, WideLayout layout) {
    mode_ = mode;
    layout_ = layout;
    write_u16(wram, kMode, mode);
    arrow_ = {};
    arrow_.start_script(action_script(SpriteRom(rom_), kArrowAnimation));
    const std::vector<std::uint16_t> all = candidates(wram);
    if (all.empty()) return false;
    targets_ = {std::find(all.begin(), all.end(), first) != all.end() ? first : all.front()};
    return true;
}

// $8C8B39
void FieldTarget::choose_all(Bytes wram, const std::vector<std::uint16_t>& from) {
    const bool nearest = (mode_ & kNearestOnly) != 0;
    const auto count = wide() && nearest ? from.size() : std::min(from.size(), kMostTargets);
    targets_.assign(from.begin(), from.begin() + static_cast<std::ptrdiff_t>(count));
    if (!nearest || targets_.size() <= kNearest) return;
    std::stable_sort(targets_.begin(), targets_.end(), [wram, extended = wide()](std::uint16_t a, std::uint16_t b) {
        return distance(wram, a, extended) < distance(wram, b, extended);
    });
    targets_.resize(kNearest);
}

void FieldTarget::move(Bytes wram, const std::vector<std::uint16_t>& from, bool back) {
    const std::uint16_t first = from.front(), last = from.back();
    if (targets_.size() > 1) {
        targets_ = {back ? last : first};
    } else if (target() == (back ? first : last)) {
        if (mode_ & kOneOnly)
            targets_ = {back ? last : first};
        else
            choose_all(wram, from);
    } else {
        const auto at = std::find(from.begin(), from.end(), target());
        const auto i = at == from.end() ? std::size_t{0} : static_cast<std::size_t>(at - from.begin());
        targets_ = {from[(i + (back ? from.size() - 1 : 1)) % from.size()]};
    }
}

FieldTarget::Step FieldTarget::step(evermore::span<std::uint8_t> wram, std::uint16_t held, WideLayout layout) {
    constexpr std::uint16_t kKeys = 0xCF00;
    PadLatch latch = read_pad_latch(wram, held);
    const std::uint16_t got = latch.take(kKeys);
    store_pad_latch(wram, latch);
    Step out;
    const bool back = pressed(got, Pad::Left) || pressed(got, Pad::Up);
    const bool forward = pressed(got, Pad::Right) || pressed(got, Pad::Down);
    if (layout != layout_) {
        layout_ = layout;
        const auto all = candidates(wram);
        if (all.empty()) {
            targets_.clear();
            out.result = Result::Cancelled;
            return out;
        }
        if (targets_.size() > 1)
            choose_all(wram, all);
        else if (std::find(all.begin(), all.end(), target()) == all.end())
            targets_ = {all.front()};
        out.changed = true;
    }
    if (back || forward) {
        const auto all = candidates(wram);
        if (all.empty()) return out;
        move(wram, all, back);
        out.changed = true;
    } else if (pressed(got, Pad::Y)) {
        out.result = Result::Cancelled;
    } else if (pressed(got, Pad::B)) {  // $8C8D5F
        out.result = Result::Chosen;
        write_u16(wram, kLastTarget, targets_.size() > 1 ? std::uint16_t{0} : target());
    }
    return out;
}

void FieldTarget::remember_for_fight(evermore::span<std::uint8_t> wram) const {
    write_u16(wram, kChosenTarget, target());
    write_u16(wram, kChosenStats, field(wram, target(), ActorWord::Stats));
}

std::vector<SpriteDraw> FieldTarget::draws(Bytes wram) {
    anim_tick(SpriteRom(rom_), arrow_, kArrowBlock);
    if (!arrow_.body()) return {};
    std::vector<SpriteDraw> out;
    for (const std::uint16_t f : targets_) {
        SpriteDraw d;
        d.x = wrap16(relative(wram, f, ActorWord::X, FieldActors::camera_x(wram)) + field(wram, f, ActorWord::Field42));
        d.y = wrap16(relative(wram, f, ActorWord::Y, FieldActors::camera_y(wram)) - kAboveFigure +
                     field(wram, f, ActorWord::Field44));
        d.attr = kArrowAttr;
        d.metasprite = arrow_.body();
        out.push_back(d);
    }
    return out;
}

std::vector<std::uint8_t> FieldTarget::title(Bytes wram) const {
    // Value block +0: Long pointer to the name ($8C8D91). Boy and dog have both in the RAM, the player named them.
    constexpr std::uint32_t kRamRecords = 0x2000, kRamBank = 0x7E0000;
    if (targets_.size() > 1) return localized(name_at(rom_, hirom_to_file(kAllText)), kAllText);
    const std::uint16_t stats = field(wram, target(), ActorWord::Stats);
    const bool party = stats < kRamRecords;
    const std::uint32_t name = party ? peek_u24(wram, stats) : peek_u24(rom_, hirom_to_file(kStatsBank + stats));
    const bool in_ram = name >> 16 == kRamBank >> 16;
    if (in_ram) return name_at(wram, name - kRamBank);
    return localized(name_at(rom_, hirom_to_file(name)), name);
}

}  // namespace evermore

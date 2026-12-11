#include "scene/field_target.h"

#include <algorithm>

#include "scene/actors.h"
#include "scene/pad.h"
#include "text/language.h"

namespace evermore {
namespace {

constexpr std::uint16_t kArrowAnimation = 0x5D72, kArrowBlock = 0x087A;
constexpr std::uint8_t kArrowAttr = 0x36;  // Priorität 3, OBJ-Zeile 3
constexpr int kAboveFigure = 0x18;
constexpr std::size_t kLastTarget = 0x05AF, kChosenTarget = 0x1451, kChosenStats = 0x1453;
// $8C89F6 mit den Flags $12 der Zielwahl: im Bild, kein Zustandsbit $5006, Lebenspunkte über 0.
constexpr std::uint16_t kNotTargetable = 0x5006;
constexpr int kLeftMargin = -8, kRightEdge = 0x108, kBottomEdge = 0xF8;
constexpr std::uint32_t kStatsBank = 0x8E0000;
constexpr std::size_t kNameLimit = 64;

std::uint16_t field(Bytes wram, std::uint16_t figure, ActorWord w) {
    return peek_u16(wram, figure + actors::w(w));
}

int relative(Bytes wram, std::uint16_t figure, ActorWord w, std::uint16_t camera) {
    return static_cast<std::int16_t>(field(wram, figure, w) - camera);
}

bool targetable(Bytes wram, std::uint16_t figure) {
    const int x = relative(wram, figure, ActorWord::X, FieldActors::camera_x(wram));
    const int y = relative(wram, figure, ActorWord::Y, FieldActors::camera_y(wram));
    if (x < kLeftMargin || x >= kRightEdge || y < kLeftMargin || y >= kBottomEdge) return false;
    return (field(wram, figure, ActorWord::State) & kNotTargetable) == 0 && field(wram, figure, ActorWord::Hp) != 0;
}

}  // namespace

std::vector<std::uint16_t> FieldTarget::candidates(Bytes wram) const {
    std::vector<std::uint16_t> out;
    std::uint16_t figure = peek_u16(wram, actors::kChain);
    for (int guard = 0; figure != 0 && guard < actors::kNpcCount + 2; ++guard) {
        if (targetable(wram, figure)) out.push_back(figure);
        figure = field(wram, figure, ActorWord::Next);
    }
    return out;
}

bool FieldTarget::start(evermore::span<std::uint8_t> wram) {
    arrow_ = {};
    arrow_.start_script(action_script(SpriteRom(rom_), kArrowAnimation));
    const std::vector<std::uint16_t> all = candidates(wram);
    if (all.empty()) return false;
    const std::uint16_t last = peek_u16(wram, kLastTarget);
    target_ = std::find(all.begin(), all.end(), last) != all.end() ? last : all.front();
    return true;
}

FieldTarget::Step FieldTarget::step(evermore::span<std::uint8_t> wram, std::uint16_t held) {
    constexpr std::uint16_t kKeys = 0xCF00;
    PadLatch latch = read_pad_latch(wram, held);
    const std::uint16_t got = latch.take(kKeys);
    store_pad_latch(wram, latch);
    Step out;
    const bool back = pressed(got, Pad::Left) || pressed(got, Pad::Up);
    const bool forward = pressed(got, Pad::Right) || pressed(got, Pad::Down);
    if (back || forward) {
        const std::vector<std::uint16_t> all = candidates(wram);
        if (all.empty()) return out;
        const auto at = std::find(all.begin(), all.end(), target_);
        const auto i = at == all.end() ? std::size_t{0} : static_cast<std::size_t>(at - all.begin());
        target_ = all[(i + (back ? all.size() - 1 : 1)) % all.size()];
        out.changed = true;
    } else if (pressed(got, Pad::Y)) {
        out.result = Result::Cancelled;
    } else if (pressed(got, Pad::B)) {  // $8C8D5F, $8E919A
        out.result = Result::Chosen;
        write_u16(wram, kLastTarget, target_);
        write_u16(wram, kChosenTarget, target_);
        write_u16(wram, kChosenStats, field(wram, target_, ActorWord::Stats));
    }
    return out;
}

std::vector<SpriteDraw> FieldTarget::draws(Bytes wram) {
    anim_tick(SpriteRom(rom_), arrow_, kArrowBlock);
    if (!arrow_.body()) return {};
    SpriteDraw d;
    d.x = wrap16(relative(wram, target_, ActorWord::X, FieldActors::camera_x(wram)) +
                 field(wram, target_, ActorWord::Field42));
    d.y = wrap16(relative(wram, target_, ActorWord::Y, FieldActors::camera_y(wram)) - kAboveFigure +
                 field(wram, target_, ActorWord::Field44));
    d.attr = kArrowAttr;
    d.metasprite = arrow_.body();
    return {d};
}

std::vector<std::uint8_t> FieldTarget::title(Bytes wram) const {
    // Werteblock +0: Langzeiger auf den Namen ($8C8D91).
    const std::uint16_t stats = field(wram, target_, ActorWord::Stats);
    const std::uint32_t name = peek_u24(rom_, hirom_to_file(kStatsBank + stats));
    std::size_t at = hirom_to_file(name);
    std::vector<std::uint8_t> out;
    for (; at < rom_.size() && out.size() < kNameLimit && rom_[at] != 0; ++at) out.push_back(rom_[at]);
    out.push_back(0);
    return localized(std::move(out), name);
}

}  // namespace evermore

#pragma once
// Targeting from the field ring menu ($8C8C6A, the Targeting entry and items): candidates from the figure
// chain, selected target, bobbing arrow above it and name for the title line. Each step is a video frame while
// the main loop is paused. The original still calls the idle loop $8F97C8, which is omitted here as elsewhere in the
// ring.
#include <cstdint>
#include <vector>
#include "core/span.h"

#include "core/bytes.h"
#include "gfx/wide_layout.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"
#include "sprite/sprite_snes.h"

namespace evermore {

// State bits ($10) that prevent attacking a figure ($8C89F6).
inline constexpr std::uint16_t kNotTargetable = 0x5006;

class FieldTarget {
public:
    // Arrow OBJ palette (pointer in bank $90) and its row ($8C8C86).
    static constexpr std::uint16_t kPalette = 0xA930;
    static constexpr int kPaletteRow = 3;
    // Who can be chosen ($05AD, $8C89F6). Mode bits: $0004 also off the screen, $0008 boy and dog, $0010 enemies,
    // $0020 figures with state bit 1, $0040 also held ones, $0400 only the dog, $0800 only the boy, $1000 only without
    // hit points, $0080 also without. Bit $0002 allows one target only, without it "all" stands between the last
    // and the first one; bit $2000 takes the three nearest to the boy when there are more.
    static constexpr std::uint16_t kFightMode = 0x0012;
    static constexpr std::size_t kLastTarget = 0x05AF;

    enum class Result : std::uint8_t { None, Cancelled, Chosen };
    struct Step {
        Result result = Result::None;
        bool changed = false;  // Target changed. Redraw the title line.
    };

    // rom must outlive the target selector.
    explicit FieldTarget(Bytes rom) : rom_(rom) {}

    // Load the arrow and select first if available, otherwise the first candidate. Returns false without candidates.
    bool start(evermore::span<std::uint8_t> wram, std::uint16_t mode, std::uint16_t first, WideLayout layout = {});
    // $8E919A: the dog and shots of the boy go for the chosen target ($1451, $1453).
    void remember_for_fight(evermore::span<std::uint8_t> wram) const;
    // Buttons from $0104: Left and Up select the previous target, Right and Down the next, Y goes back and B confirms.
    Step step(evermore::span<std::uint8_t> wram, std::uint16_t held, WideLayout layout = {});
    // Tick the arrow animation and place the arrow above the target ($8C8C2D, $8C8C39).
    std::vector<SpriteDraw> draws(Bytes wram);
    // Target's name from its value block, including the terminating zero.
    std::vector<std::uint8_t> title(Bytes wram) const;
    std::uint16_t target() const { return targets_.empty() ? std::uint16_t{0} : targets_.front(); }
    bool wide() const { return layout_.width() > kSnesWidth; }
    const std::vector<std::uint16_t>& targets() const { return targets_; }  // more than one with "all"

private:
    std::vector<std::uint16_t> candidates(Bytes wram) const;
    void choose_all(Bytes wram, const std::vector<std::uint16_t>& from);
    void move(Bytes wram, const std::vector<std::uint16_t>& from, bool back);

    Bytes rom_;
    ActorBlock arrow_{};
    std::vector<std::uint16_t> targets_;
    WideLayout layout_;
    std::uint16_t mode_ = kFightMode;
};

}  // namespace evermore

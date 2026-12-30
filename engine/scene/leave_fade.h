#pragma once
// The way out of the map loop, $8EE563: one frame of waiting for the idle loop, then per frame a volume command and the
// picture one step darker, at the end all voices off and the picture off ($8085D8). Title and demo leave this way.
#include <cstdint>
#include <optional>

#include "script/memory.h"

namespace evermore {

class LeaveFade {
public:
    struct Sound {
        std::optional<std::uint8_t> volume;  // command $28
        bool voices_off = false;             // then commands $1A and $1C
    };
    explicit LeaveFade(std::uint8_t brightness) : left_(brightness & script::kFullBrightness) {}

    // One frame; inidisp is the brightness the next vertical blank shows. A picture that is off stays off.
    Sound step(std::uint8_t& inidisp) {
        Sound sound;
        switch (phase_) {
            case Phase::Waiting:
                phase_ = Phase::Fading;
                break;
            case Phase::Fading:
                sound.volume = static_cast<std::uint8_t>(left_ << 4);
                inidisp = static_cast<std::uint8_t>((inidisp & script::kForcedBlank) | left_);
                if (--left_ > 0) break;
                sound.voices_off = true;
                phase_ = Phase::Blank;
                break;
            case Phase::Blank:
                inidisp = script::kForcedBlank | script::kFullBrightness;
                phase_ = Phase::Done;
                break;
            case Phase::Done:
                break;
        }
        return sound;
    }
    bool silent() const { return phase_ == Phase::Blank || phase_ == Phase::Done; }
    bool done() const { return phase_ == Phase::Done; }

private:
    enum class Phase : std::uint8_t { Waiting, Fading, Blank, Done };
    Phase phase_ = Phase::Waiting;
    int left_ = 0;  // $0B7F
};

}  // namespace evermore

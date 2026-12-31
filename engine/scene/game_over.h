#pragma once
// Logical state for Game Over following the boy's death ($8EE124). The next pass fades the map in 32 steps,
// lays the boy and dog down, sets the text "Sadly, ... never came back...", fades them out, waits for a
// button and goes dark. Then restart at the logo and title, or, if the map's death script set flag $496
// (jungle before the raptors), go to name entry and start a new game directly in the jungle (flag $499).
// The runner and figures pause during this sequence ($143E = $FFFF).
//
// scene/game_over_snes calculates console colors. scene/script_map_death drives the sequence.
#include <cstdint>

namespace evermore {

struct GameOver {
    enum class Phase : std::uint8_t { Dim, Text, Hide, Wait, Dark, Done };
    enum class End : std::uint8_t { Title, NewGame };
    static constexpr int kFadeSteps = 32;  // Fraction of 256 in steps of 8

    Phase phase = Phase::Dim;
    End end = End::Title;
    int step = 0;  // Step in Dim and Hide, brightness in Dark

    // Fraction of 256 still visible for the map and secondary figures, or the boy, dog and HUD.
    int scene_light() const { return phase == Phase::Dim ? 256 - 8 * step : 0; }
    int party_light() const {
        if (phase == Phase::Hide) return 256 - 8 * step;
        return phase < Phase::Hide ? 256 : 0;
    }
};

}  // namespace evermore

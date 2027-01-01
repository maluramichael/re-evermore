#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "autopilot/autopilot.h"
#include "check.h"
#include "game_support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

struct VictoryCueProbe {
    explicit VictoryCueProbe(int rate) : hz(rate) {}

    void sample(evermore::span<const std::int16_t> samples) {
        peak = 0;
        for (const auto sample : samples) peak = std::max(peak, std::abs(int(sample)));
    }

    bool observe(int song, int frame) {
        if (song == 26) {
            ++cue_steps;
            if (cue_steps == 1) first_frame = frame;
            if (!first_field_step && frame != first_frame) first_field_step = cue_steps;
            // The old battle track can still be heard just after the request.
            if (cue_steps > hz && peak > 32) {
                if (!first_victory_note) first_victory_note = cue_steps;
                ++audible_steps;
            }
            if (audible_steps) {
                quiet_steps = peak > 32 ? 0 : quiet_steps + 1;
                longest_gap = std::max(longest_gap, quiet_steps);
            }
        }
        if (song == 46 && ++second_wave_steps >= hz * 3 / 2 && peak > 500) second_wave_audible = true;
        return !second_wave_audible;
    }

    int hz;
    int peak = 0;
    int cue_steps = 0;
    int first_frame = 0;
    int first_field_step = 0;
    int first_victory_note = 0;
    int audible_steps = 0;
    int quiet_steps = 0;
    int longest_gap = 0;
    int second_wave_steps = 0;
    bool second_wave_audible = false;
};

}  // namespace

EVERMORE_TEST_DATA(audio_guardbot_victory_cue) {
    const auto data = test::game_data(rom_dir);
    if (!data) return skip("European ROM missing from " + rom_dir);

    for (const int hz : {50, 60}) {
        VictoryCueProbe probe(hz);
        autopilot::Options o;
        o.route = std::filesystem::path(__FILE__).parent_path() / "playthrough";
        o.last_section = 6;
        o.logic_hz = hz;
        o.audio = [&](evermore::span<const std::int16_t> samples) { probe.sample(samples); };
        o.shown = [&](const game::Game& game, int) {
            const auto& scene = game.flow().scene();
            return probe.observe(scene.song(), scene.frame());
        };
        const auto result = autopilot::play(*data, o);
        const std::string rate = std::to_string(hz) + " Hz: ";
        check(result.failure.empty() && probe.second_wave_audible && probe.second_wave_steps <= hz * 2,
              rate + "song 46 becomes audible after its upload");
        check(probe.first_victory_note >= hz * 14 / 10 && probe.first_victory_note <= hz * 16 / 10,
              rate + std::to_string(probe.first_victory_note) + " steps until the first victory note");
        check(probe.first_field_step > 0 && std::abs(probe.first_field_step - probe.first_victory_note) <= hz / 8,
              rate + "field animation resumes at the start of the cue");
        check(probe.cue_steps >= hz * 635 / 100 && probe.cue_steps <= hz * 64 / 10,
              rate + std::to_string(probe.cue_steps) + " steps between the requests for songs 26 and 46");
        check(probe.audible_steps >= hz * 47 / 10 && probe.longest_gap <= hz / 8,
              rate + std::to_string(probe.audible_steps) + " audible steps of the victory cue before song 46");
    }
}

#pragma once
// Autopilot (HANDBUCH.md section 30): plays the route in one run from power on, headless, without real time and
// without a sound device. Only controller buttons go into the game, the same way as the keyboard (Game::update
// with the default mapping); no save state, no jump, no set state. The only help is the switch god_mode (boy and
// dog do not die), every intervention is counted.
//
// The run goes red when a goal is not reached within its time limit, a script VM stops or the engine reports a
// branch without rebuild (also the sound driver: the sound chip computes silently along).
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include "core/span.h"

#include "game/game.h"
#include "game/game_data.h"
#include "gfx/image.h"

namespace evermore::autopilot {

struct Result;

struct Options {
    std::filesystem::path route;  // folder with NN_name.route (route.h)
    bool god_mode = false;
    int logic_hz = 60;
    int last_section = 0;  // play only this many sections, 0 = all
    // Targeted check: play once up to before section shift_section (1-based, 0 = off), keep the state in memory and
    // from there play on once each with shift_first..shift_last extra empty frames. One line in log per shift;
    // failure names the red ones.
    int shift_section = 0, shift_first = 0, shift_last = 0;
    // Picture at a waypoint ("03-behaelter"), empty: no pictures.
    std::function<void(const std::string& name, const Image& picture)> picture;
    // Progress per section and at the end, empty: nothing.
    std::function<void(const std::string& line)> log;
    // For watching (showcase.h); without them play computes as fast as possible and without a window.
    bool sound_device = false;  // sound audible; otherwise the sound chip computes silently along
    bool music = true;          // false: effects only, no song (-showcase-nomusic)
    // After every logic frame, with the slice step of the current waypoint; false: abort.
    std::function<bool(const game::Game& game, int step)> shown;
    std::function<void(const game::Game& game, const Result& result)> finished;
    // The sound of every logic frame (L, R alternating, game::output_rate), for the recording (record.h).
    std::function<void(evermore::span<const std::int16_t> lr)> audio;
};

struct Result {
    std::string failure;             // why the way is not at its end, empty: arrived
    std::string state;               // plus: scene, figures, scripts, inventory at that place
    std::vector<std::string> gaps;   // messages "without rebuild", once each, with the frame of first occurrence
    std::vector<std::string> known;  // likewise, listed as known in the route (gap)
    std::vector<std::string> stale;  // listed as known but no longer reported
    int spared = 0;                  // how often god_mode prevented death
    std::vector<std::pair<std::string, int>> helped;  // the same per section, only those with help
    long long frames = 0;                             // logic frames played
    double seconds = 0;                               // real duration
    bool stopped = false;                             // ended from outside (window closed, Esc, -quit)
    bool arrived() const { return failure.empty() && !stopped; }
    bool clean() const { return arrived() && gaps.empty() && stale.empty(); }
};

// The route beside the program: <folder>/playthrough, otherwise tests/playthrough of the repo if folder is its
// .local/bin. Empty if neither is there.
std::filesystem::path default_route(const std::filesystem::path& exe_folder);

// data must be loaded with an empty save: the route starts a new game.
Result play(const game::GameData& data, const Options& options);

}  // namespace evermore::autopilot

#pragma once
// Headless playing for -shot-at, -shots and -goto: one logic frame per pass, without real time and without
// picture. The keys of the test channel go to a window of its own that is never shown: the same way as otherwise
// (window messages), but without a real keyboard and focus, so with equal inputs always the same state.
#include <optional>

#include "game/game.h"
#include "game/input.h"
#include "platform/window.h"

namespace evermore::game {

// At most this many passes per target, a good 30 minutes of play at 60 Hz.
constexpr int kMaxHeadlessSteps = 120000;

class HeadlessRun {
public:
    // script: the test channel -keys, here as its own copy. The original stays untouched and sends the visible
    // window everything up to the reached frame when play goes on, including the keys still held.
    HeadlessRun(Game& game, const std::optional<KeyScript>& script);
    ~HeadlessRun();  // takes the test channel off the game again
    HeadlessRun(const HeadlessRun&) = delete;
    HeadlessRun& operator=(const HeadlessRun&) = delete;

    // Plays until the scene has reached frame frame (true at once if it is there already). false if frame lies
    // before the frame this run begins at (after -load, -goto, -start: that frame only exists from another place),
    // or if it does not come within kMaxHeadlessSteps passes.
    bool play_to(int frame);

private:
    Game& game_;
    int first_frame_;
    std::optional<KeyScript> script_;
    Window window_;
};

}  // namespace evermore::game

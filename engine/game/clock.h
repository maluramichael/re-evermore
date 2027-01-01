#pragma once
// Fixed logic tick: 60 Hz per docs/plan.md, with -hz 50 as the Europe ROM (the scenes count PAL frames, at 50 Hz
// they run at the original's speed). This clock only says how many logic frames are due; picture and sound follow
// the logic frames (game/game_audio.h).
#include "platform/os.h"

#include <functional>

#include "debug/debug_keys.h"

namespace evermore::game {

constexpr int kDefaultLogicHz = 60;
constexpr int kPalLogicHz = 50;
// Fast forward (Tab): at least this many logic frames per due frame.
constexpr int kFastForward = debug::kTabSpeed;
// Catch up at most this many frames at once; whatever hung longer (window dragged, breakpoint) is dropped.
constexpr int kMaxCatchUp = 4;

// How many logic frames run in this pass: none when paused (or one with "one frame on"), otherwise speed times
// the due ones (step with + and -, debug_keys.h), with fast forward (Tab) at least kFastForward times them. A pure
// decision, tested without a clock.
int logic_steps(bool paused, bool step_once, bool fast, int speed, int due);

// The counter the clock reads; a test gives one that starts at any uptime.
struct TickSource {
    std::function<long long()> now;
    long long per_second = 1;
};
// QueryPerformanceCounter, outside Windows std::chrono::steady_clock.
TickSource system_ticks();

// Counts due ticks via the performance counter.
class FrameClock {
public:
    explicit FrameClock(int hz, TickSource ticks = system_ticks());
    // Ticks since the last call, at most kMaxCatchUp.
    int due();
    // Milliseconds until the next tick (0 if it is already there).
    double ms_to_next() const;

private:
    TickSource ticks_;
    long long period_ = 1;
    long long next_ = 0;
};

// Waits until the next tick or (Windows) until a window message arrives, with a high-resolution timer (otherwise
// Windows rounds waits up to 15.6 ms). RAII for the handle. Outside Windows it simply sleeps.
class TickWaiter {
public:
    TickWaiter();
    ~TickWaiter();  // NOLINT(performance-trivially-destructible): closes the handle on Windows
    TickWaiter(const TickWaiter&) = delete;
    TickWaiter& operator=(const TickWaiter&) = delete;
    void wait(double ms);

private:
#ifdef _WIN32
    HANDLE timer_ = nullptr;
#endif
};

}  // namespace evermore::game

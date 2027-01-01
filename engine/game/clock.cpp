#include "game/clock.h"

#include <chrono>
#include <cmath>
#include <thread>
#include <utility>

namespace evermore::game {
namespace {
#ifdef _WIN32
constexpr double kHundredNsPerMs = 10000.0;
#endif
}  // namespace

int logic_steps(bool paused, bool step_once, bool fast, int speed, int due) {
    if (paused) return step_once ? 1 : 0;
    const int factor = speed < 1 ? 1 : speed;
    return due * (fast && factor < kFastForward ? kFastForward : factor);
}

TickSource system_ticks() {
#ifdef _WIN32
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    const auto now = []() -> long long {
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return t.QuadPart;
    };
    return {now, f.QuadPart};
#else
    const auto now = []() -> long long {
        return static_cast<long long>(std::chrono::steady_clock::now().time_since_epoch().count());
    };
    return {now, std::chrono::steady_clock::period::den / std::chrono::steady_clock::period::num};
#endif
}

FrameClock::FrameClock(int hz, TickSource ticks) : ticks_(std::move(ticks)) {
    period_ = ticks_.per_second / (hz > 0 ? hz : kDefaultLogicHz);
    next_ = ticks_.now() + period_;
}

int FrameClock::due() {
    const long long t = ticks_.now();
    int n = 0;
    while (t >= next_ && n < kMaxCatchUp) {
        next_ += period_;
        ++n;
    }
    if (t >= next_) next_ = t + period_;  // too far behind: drop the backlog instead of catching up
    return n;
}

double FrameClock::ms_to_next() const {
    const long long left = next_ - ticks_.now();
    return left > 0 ? 1000.0 * static_cast<double>(left) / static_cast<double>(ticks_.per_second) : 0.0;
}

#ifdef _WIN32
TickWaiter::TickWaiter() {
    // The high-resolution timer exists only from Windows 10 1803 (CreateWaitableTimerExW from Vista): look it up at
    // run time; otherwise the simple timer, which also runs on Windows XP.
    using CreateTimerEx = HANDLE(WINAPI*)(LPSECURITY_ATTRIBUTES, LPCWSTR, DWORD, DWORD);
    constexpr DWORD kHighResolution = 0x2;  // CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
    const auto create_ex =
        reinterpret_cast<CreateTimerEx>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "CreateWaitableTimerExW"));
    if (create_ex) timer_ = create_ex(nullptr, nullptr, kHighResolution, TIMER_ALL_ACCESS);
    if (!timer_) timer_ = CreateWaitableTimerW(nullptr, FALSE, nullptr);
}

TickWaiter::~TickWaiter() {
    if (timer_) CloseHandle(timer_);
}

void TickWaiter::wait(double ms) {
    if (ms <= 0) return;
    LARGE_INTEGER due;
    due.QuadPart = -static_cast<long long>(std::ceil(ms * kHundredNsPerMs));  // negative: relative, 100 ns
    if (timer_ && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) {
        MsgWaitForMultipleObjects(1, &timer_, FALSE, INFINITE, QS_ALLINPUT);
    } else {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(std::ceil(ms)), QS_ALLINPUT);
    }
}
#else
TickWaiter::TickWaiter() = default;
TickWaiter::~TickWaiter() = default;

void TickWaiter::wait(double ms) {
    if (ms > 0) std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(ms));
}
#endif

}  // namespace evermore::game

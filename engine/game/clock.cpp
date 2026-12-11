#include "game/clock.h"

#include <cmath>

namespace evermore::game {
namespace {
constexpr double kHundredNsPerMs = 10000.0;
}

int logic_steps(bool paused, bool step_once, bool fast, int speed, int due) {
    if (paused) return step_once ? 1 : 0;
    const int factor = speed < 1 ? 1 : speed;
    return due * (fast && factor < kFastForward ? kFastForward : factor);
}

FrameClock::FrameClock(int hz) {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    freq_ = f.QuadPart;
    period_ = freq_ / (hz > 0 ? hz : kDefaultLogicHz);
    next_ = now() + period_;
}

long long FrameClock::now() const {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

int FrameClock::due() {
    const long long t = now();
    int n = 0;
    while (t >= next_ && n < kMaxCatchUp) {
        next_ += period_;
        ++n;
    }
    if (t >= next_) next_ = t + period_;  // zu weit hinten: Rückstand verwerfen statt nachzuholen
    return n;
}

double FrameClock::ms_to_next() const {
    const long long left = next_ - now();
    return left > 0 ? 1000.0 * static_cast<double>(left) / static_cast<double>(freq_) : 0.0;
}

TickWaiter::TickWaiter() {
    // Den hochauflösenden Zeitgeber gibt es erst ab Windows 10 1803 (CreateWaitableTimerExW ab Vista): zur Laufzeit
    // suchen; sonst der einfache Zeitgeber, der auch unter Windows XP läuft.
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
    due.QuadPart = -static_cast<long long>(std::ceil(ms * kHundredNsPerMs));  // negativ: relativ, 100 ns
    if (timer_ && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) {
        MsgWaitForMultipleObjects(1, &timer_, FALSE, INFINITE, QS_ALLINPUT);
    } else {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(std::ceil(ms)), QS_ALLINPUT);
    }
}

}  // namespace evermore::game

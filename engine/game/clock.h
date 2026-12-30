#pragma once
// Fester Logik-Takt: 60 Hz laut docs/plan.md, mit -hz 50 wie die Europa-ROM (die Szenen zählen PAL-Bilder, mit
// 50 Hz laufen sie im Tempo des Originals). Diese Uhr sagt nur, wie viele Logikbilder fällig sind; Bild und Ton
// folgen den Logikbildern (game/game_audio.h).
#include "platform/os.h"

#include <functional>

#include "debug/debug_keys.h"

namespace evermore::game {

constexpr int kDefaultLogicHz = 60;
constexpr int kPalLogicHz = 50;
// Schneller Vorlauf (Tab): mindestens so viele Logikbilder je fälligem Bild.
constexpr int kFastForward = debug::kTabSpeed;
// Höchstens so viele Bilder auf einmal nachholen; was länger hing (Fenster gezogen, Haltepunkt), fällt weg.
constexpr int kMaxCatchUp = 4;

// Wie viele Logikbilder in diesem Durchlauf laufen: in der Pause keins (oder eins mit "ein Bild weiter"), sonst das
// speed-fache der fälligen (Stufe mit + und -, debug_keys.h), mit schnellem Vorlauf (Tab) mindestens das
// kFastForward-fache. Reine Entscheidung, getestet ohne Uhr.
int logic_steps(bool paused, bool step_once, bool fast, int speed, int due);

// The counter the clock reads; a test gives one that starts at any uptime.
struct TickSource {
    std::function<long long()> now;
    long long per_second = 1;
};
// QueryPerformanceCounter, outside Windows std::chrono::steady_clock.
TickSource system_ticks();

// Zählt fällige Takte über den Leistungszähler.
class FrameClock {
public:
    explicit FrameClock(int hz, TickSource ticks = system_ticks());
    // Takte seit dem letzten Aufruf, höchstens kMaxCatchUp.
    int due();
    // Millisekunden bis zum nächsten Takt (0, wenn er schon da ist).
    double ms_to_next() const;

private:
    TickSource ticks_;
    long long period_ = 1;
    long long next_ = 0;
};

// Wartet bis zum nächsten Takt oder (Windows) bis eine Fensternachricht kommt, mit einem hochauflösenden Zeitgeber
// (sonst rundet Windows Wartezeiten auf bis zu 15,6 ms). RAII für das Handle. Außerhalb von Windows schläft es einfach.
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

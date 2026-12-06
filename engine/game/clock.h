#pragma once
// Fester Logik-Takt: 60 Hz laut docs/plan.md, mit -hz 50 wie die Europa-ROM (die Szenen zählen PAL-Bilder, mit
// 50 Hz laufen sie im Tempo des Originals). Die Musik hängt nicht daran (eigener Takt des Tonchips, audio/music.h).
#include <windows.h>

namespace evermore::game {

constexpr int kDefaultLogicHz = 60;
constexpr int kPalLogicHz = 50;
// Schneller Vorlauf (Tab): so viele Logikbilder je fälligem Bild.
constexpr int kFastForward = 8;
// Höchstens so viele Bilder auf einmal nachholen; was länger hing (Fenster gezogen, Haltepunkt), fällt weg.
constexpr int kMaxCatchUp = 4;

// Wie viele Logikbilder in diesem Durchlauf laufen: in der Pause keins (oder eins mit "ein Bild weiter"), mit
// schnellem Vorlauf das kFastForward-fache der fälligen. Reine Entscheidung, getestet ohne Uhr.
int logic_steps(bool paused, bool step_once, bool fast, int due);

// Zählt fällige Takte über den Leistungszähler (QueryPerformanceCounter).
class FrameClock {
public:
    explicit FrameClock(int hz);
    // Takte seit dem letzten Aufruf, höchstens kMaxCatchUp.
    int due();
    // Millisekunden bis zum nächsten Takt (0, wenn er schon da ist).
    double ms_to_next() const;

private:
    long long now() const;
    long long freq_ = 1;
    long long period_ = 1;
    long long next_ = 0;
};

// Wartet bis zum nächsten Takt oder bis eine Fensternachricht kommt, mit einem hochauflösenden Zeitgeber (sonst
// rundet Windows Wartezeiten auf bis zu 15,6 ms). RAII für das Handle.
class TickWaiter {
public:
    TickWaiter();
    ~TickWaiter();
    TickWaiter(const TickWaiter&) = delete;
    TickWaiter& operator=(const TickWaiter&) = delete;
    void wait(double ms);

private:
    HANDLE timer_ = nullptr;
};

}  // namespace evermore::game

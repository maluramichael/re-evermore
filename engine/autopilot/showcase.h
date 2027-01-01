#pragma once
// Showcase (HANDBUCH.md section 31, -showcase): the same run as autopilot::play, visible in a tile. The window
// never takes the focus, does not stay on top, knows no fullscreen and reads no ini; real inputs do not change the
// run, Esc and close end it. Top right are the step of the way (step in the route, docs/plan.md) and the number of
// helps, at the end "done, helps: n" for kShowcaseLinger seconds, then the run ends by itself (with hold only on
// closing). Sound only on
// explicit request. Movies (logo, title, intro) run without sound in time lapse, so that one gets to see the
// playing right away; the ticks stay the same. After a click into the window (only it gets the focus)
// + doubles and - halves the speed, above kMaxShowcaseSpeed it runs unthrottled ("max"). Up to 2x every logic
// frame is drawn, above with the pause showcase_present_gap, so that drawing does not slow the time lapse.
#include "platform/os.h"

#include <functional>
#include <optional>
#include <string>

#include "autopilot/autopilot.h"
#include "platform/display.h"

namespace evermore::autopilot {

constexpr int kMaxShowcaseSpeed = 128;
constexpr int kShowcaseUnlocked = 2 * kMaxShowcaseSpeed;  // the step above: unthrottled
constexpr int kShowcaseFilmSpeed = 16;                    // minimum speed in movies: the intro in about 20 s
constexpr double kShowcaseLinger = 10;                    // seconds of final picture

struct ShowcaseOptions {
    std::optional<Rect> window;  // outer size in real pixels, empty: the engine's start size
    int speed = 1;               // 1 = real time, up to kMaxShowcaseSpeed; kShowcaseUnlocked
    bool sound = false;          // only with speed 1: faster the sound would run ahead
    bool visible = true;         // false: window stays hidden (tests)
    bool hold = false;           // open at the end until Esc or close
    double linger = kShowcaseLinger;
    double quit_after = -1;  // abort after this many seconds, < 0: no limit
    // Test seam: the window once it is up.
    std::function<void(HWND)> opened;
};

// Seconds per logic frame; film: a movie scene is running (game::Flow::film_running).
double showcase_frame_seconds(int logic_hz, const ShowcaseOptions& watch, bool film);
// Pause from the end of drawing to the next picture: twice as long as the last one took, at least 7 ms, at most
// 0.25 s (HANDBUCH.md section 31). Measured from the start it would already be over with expensive pictures.
double showcase_present_gap(double draw_seconds);
// Speed after + (direction > 0) or -: doubled or halved, 1 to kMaxShowcaseSpeed and unthrottled above.
int showcase_speed_step(int speed, int direction);
// "4x" or "max".
std::string speed_caption(int speed);
// Whether the final picture is still up since seconds after the end. Hidden, nobody can close: hold does not count.
bool lingering(const ShowcaseOptions& watch, double since);
// The overlay top right in the picture.
void draw_caption(Image& img, const std::string& caption);
// The shown picture: game picture with the overlay top right.
Image showcase_picture(const game::Game& game, const std::string& caption);
// Overlay during the run and at its end (result says whether it arrived).
std::string step_caption(int step, int helps);
std::string end_caption(const Result& result);

// options.picture and options.log as with play; options.shown, options.finished and options.sound_device are set
// by the run itself.
Result showcase(const game::GameData& data, Options options, const ShowcaseOptions& watch);

}  // namespace evermore::autopilot

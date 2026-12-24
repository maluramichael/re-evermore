#include "autopilot/showcase.h"
#include "re/cpp17.h"

#include <algorithm>
#include <chrono>

#include "debug/debug_text.h"
#include "game/clock.h"
#include "game/game.h"
#include "platform/window.h"

namespace evermore {
namespace autopilot {
namespace {

constexpr std::uint32_t kCaptionColor = 0xFFFFE060u;
// So weit darf das Zeichnen hinter der Uhr liegen, bevor sie nachgestellt wird (Fenster verschoben, Rechner voll).
constexpr double kMaxLag = 0.1;
constexpr double kIdleMs = 50;

WindowOptions window_options(const ShowcaseOptions& watch) {
    WindowOptions o;
    o.title = L"re-evermore Autopilot";
    o.visible = watch.visible;
    o.spectator = true;
    o.bounds = watch.window;
    return o;
}

// Zuschauer: zeichnet im Takt, nimmt + und - und beendet den Lauf bei Esc, Schließen oder nach quit_after.
class Screen {
public:
    Screen(const ShowcaseOptions& watch, int logic_hz) : watch_(watch), window_(window_options(watch)), hz_(logic_hz) {
        if (watch_.opened) watch_.opened(window_.hwnd());
    }

    // Nach jedem Logikbild. false: abbrechen.
    bool show(const game::Game& game, const std::string& caption) {
        const double frame = showcase_frame_seconds(hz_, watch_, game.flow().film_running());
        if (frame >= 1.0 / (hz_ * 2) || seconds() >= next_) {
            const double begin = seconds();
            window_.present(showcase_picture(game, caption + " " + speed_caption(watch_.speed)));
            next_ = seconds() + showcase_present_gap(seconds() - begin);
        }
        due_ += frame;
        if (seconds() - due_ > kMaxLag) due_ = seconds();
        while (open()) {
            const double wait = due_ - seconds();
            if (wait <= 0) return true;
            waiter_.wait(wait * 1000);
        }
        return false;
    }

    // Das Schlussbild stehen lassen (lingering); Esc und Schließen beenden sofort.
    void finish(const Image& picture) {
        window_.present(picture);
        const double end = seconds();
        while (open() && lingering(watch_, seconds() - end)) waiter_.wait(kIdleMs);
    }

private:
    double seconds() const { return std::chrono::duration<double>(std::chrono::steady_clock::now() - begin_).count(); }
    bool open() {
        if (!window_.pump() || window_.key_down(VK_ESCAPE)) return false;
        speed_keys();
        return watch_.quit_after < 0 || seconds() < watch_.quit_after;
    }

    // Nur beim Drücken. Mit Ton bleibt das Originaltempo, schneller liefe er davon.
    void speed_keys() {
        const bool up = window_.key_down(VK_OEM_PLUS) || window_.key_down(VK_ADD);
        const bool down = window_.key_down(VK_OEM_MINUS) || window_.key_down(VK_SUBTRACT);
        const int direction = static_cast<int>(up) - static_cast<int>(down);
        if (direction != held_ && direction != 0 && !watch_.sound)
            watch_.speed = showcase_speed_step(watch_.speed, direction);
        held_ = direction;
    }

    ShowcaseOptions watch_;
    Window window_;
    game::TickWaiter waiter_;
    const std::chrono::steady_clock::time_point begin_ = std::chrono::steady_clock::now();
    const int hz_;     // Logikbilder je Sekunde im Originaltempo
    double due_ = 0;   // wann das nächste dran ist, ab begin_
    double next_ = 0;  // über 2x: frühestens dann wird wieder gezeichnet
    int held_ = 0;     // gedrückte Tempotaste: 1 schneller, -1 langsamer
};

}  // namespace

double showcase_frame_seconds(int logic_hz, const ShowcaseOptions& watch, bool film) {
    const int speed = film && !watch.sound ? std::max(watch.speed, kShowcaseFilmSpeed) : watch.speed;
    return speed >= kShowcaseUnlocked ? 0.0 : 1.0 / (logic_hz * speed);
}

double showcase_present_gap(double draw_seconds) {
    return re::clamp(2 * draw_seconds, 0.007, 0.25);
}

int showcase_speed_step(int speed, int direction) {
    if (direction > 0) return speed * 2 > kMaxShowcaseSpeed ? kShowcaseUnlocked : speed * 2;
    return speed >= kShowcaseUnlocked ? kMaxShowcaseSpeed : std::max(speed / 2, 1);
}

std::string speed_caption(int speed) {
    return speed >= kShowcaseUnlocked ? "max" : std::to_string(speed) + "x";
}

bool lingering(const ShowcaseOptions& watch, double since) {
    return (watch.hold && watch.visible) || since < watch.linger;
}

void draw_caption(Image& img, const std::string& caption) {
    // Schrift ASCII, Kleinbuchstaben erscheinen groß (debug/debug_text.h).
    const int w = static_cast<int>(caption.size()) * debug::kCellWidth + 3;
    debug::darken(img, img.width - w, 0, w, debug::kCellHeight + 3);
    debug::draw_text(img, img.width - w + 2, 2, caption, kCaptionColor);
}

Image showcase_picture(const game::Game& game, const std::string& caption) {
    Image img = game.picture();
    draw_caption(img, caption);
    return img;
}

std::string step_caption(int step, int helps) {
    return "Schritt S" + std::to_string(step) + ", Hilfen: " + std::to_string(helps);
}

std::string end_caption(const Result& result) {
    return (result.arrived() ? "fertig, Hilfen: " : "Abbruch, Hilfen: ") + std::to_string(result.spared);
}

Result showcase(const game::GameData& data, Options options, const ShowcaseOptions& watch) {
    options.sound_device = watch.sound && watch.speed == 1;
    ShowcaseOptions run = watch;
    run.sound = options.sound_device;  // ohne Tongerät auch Zeitraffer und Tempotasten
    Screen screen(run, options.logic_hz);
    options.shown = [&screen](const game::Game& game, int step) {
        return screen.show(game, step_caption(step, game.flow().report().spared));
    };
    options.finished = [&screen](const game::Game& game, const Result& result) {
        if (!result.stopped) screen.finish(showcase_picture(game, end_caption(result)));
    };
    return play(data, options);
}

}  // namespace autopilot
}  // namespace evermore

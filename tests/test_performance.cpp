// The performance display of anvil (re/perf.h) on the window picture: off it changes nothing, on it sits in the top
// right corner, a run that does not allow it never shows it. With EVERMORE_E2E_OUT, one picture per level.
#include <cstdlib>
#include <filesystem>
#include <memory>

#include "check.h"
#include "core/utf8.h"
#include "picture_file.h"
#include "platform/window.h"

using namespace evermore;
using evermore::test::check;

namespace {

// renderer: a name for make_presenter; the SDL window has only its own way and ignores it.
void check_renderer(const std::string& renderer) {
    WindowOptions o;
    o.renderer = renderer;
    o.visible = false;
    o.client_w = 768;
    o.client_h = 672;
    const auto window = std::make_unique<Window>(o);
    Image frame(kSnesWidth, kSnesHeight);
    for (std::uint32_t& p : frame.pixels) p = 0xFF406080u;
    const auto shown = [&window, &frame](re::perf::Level level) {
        window->performance().set_level(level);
        window->present(frame);
        Image out;
        check(window->read_back(out), "window picture read back");
        return out;
    };
    const Image off = shown(re::perf::Level::Off);
    const Image small = shown(re::perf::Level::Small);
    const Image detailed = shown(re::perf::Level::Detailed);
    check(small.pixels != off.pixels, "small: drawn");
    check(detailed.pixels != small.pixels, "detailed: another picture");
    bool only_top_right = true;
    for (int y = 0; y < off.height; ++y)
        for (int x = 0; x < off.width; ++x)
            if (off.at(x, y) != detailed.at(x, y) && (x < off.width / 2 || y >= off.height / 2)) only_top_right = false;
    check(only_top_right, "detailed: nothing outside the top right quarter");
    check(frame.pixels == std::vector<std::uint32_t>(frame.pixels.size(), 0xFF406080u), "the game frame stays clean");
    window->performance().set_allowed(false);
    check(shown(re::perf::Level::Detailed).pixels == off.pixels, "not allowed: the picture of a run without it");
    if (const char* dir = std::getenv("EVERMORE_E2E_OUT")) {
        const std::filesystem::path out = std::filesystem::path(dir) / "performance";
        std::filesystem::create_directories(out);
        save_png(off, (out / widen(renderer + "-off.png")).wstring());
        save_png(small, (out / widen(renderer + "-small.png")).wstring());
        save_png(detailed, (out / widen(renderer + "-detailed.png")).wstring());
    }
}

}  // namespace

// "auto" is Direct3D 9 where there is one.
EVERMORE_TEST(performance_display_draws_on_the_window_picture_only_when_allowed) {
    check_renderer("auto");
    check_renderer("gdi");
}

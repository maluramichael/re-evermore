#pragma once
// Background mode for test runs while someone is working or playing on the machine (HANDBUCH.md section 18).
// Template: re-playbook/templates/engine/background.h (from re-sacredgold engine/core/background.h).
//
// On: environment variable EVERMORE_BACKGROUND=1 (any value but empty and "0") or option -background; the app
// then sets the variable itself (set_background_mode), so that started child processes (setup -> engine,
// test -> engine) inherit it. -quit and other unattended runs set it too.
//
// Effect, everywhere the engine would otherwise take the foreground:
// - Window: without activation behind all others and outside all screens (re::Window of anvil), no focus.
//   "Behind" alone is not enough: on an empty desktop the test windows flashed up.
// - No fullscreen, Alt+Enter without effect, no mode changes of the monitor.
// - Never capture the mouse (no ClipCursor), do not hide the mouse pointer.
// - No sound.
// - No MessageBox: errors only to the log and as exit code.
// - Do not read and do not write the settings file (evermore.ini), so that test runs are reproducible.
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
#endif

namespace evermore {

constexpr const char* kBackgroundEnv = "EVERMORE_BACKGROUND";

inline bool background_mode() {
#ifdef _WIN32
    char buf[8] = {};
    const DWORD n = GetEnvironmentVariableA(kBackgroundEnv, buf, sizeof(buf));
    return n > 0 && n < sizeof(buf) && std::strcmp(buf, "0") != 0;
#else
    const char* v = std::getenv(kBackgroundEnv);
    return v != nullptr && *v != '\0' && std::strcmp(v, "0") != 0;
#endif
}

// For -background: sets the variable in the own process, child processes inherit it.
inline void set_background_mode(bool on) {
#ifdef _WIN32
    // Not SetEnvironmentVariableA: std::getenv, which anvil reads (re/background.h), would keep the old value.
    _putenv_s(kBackgroundEnv, on ? "1" : "");
#elif defined(__APPLE__) || defined(__linux__)
    if (on)
        setenv(kBackgroundEnv, "1", 1);
    else
        unsetenv(kBackgroundEnv);
#endif
}

}  // namespace evermore

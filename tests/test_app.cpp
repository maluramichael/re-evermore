// evermore.exe end to end: command line and a real start in background mode, invisible to the user.
#include <windows.h>

#include <shellapi.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "autopilot/showcase.h"
#include "check.h"
#include "core/utf8.h"
#include "debug/debug_keys.h"
#include "gfx/image.h"
#include "options.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr char kUsaRomName[] = "Secret of Evermore (USA).sfc";

// The program sits beside evermore_test.exe (tools/build.py puts all executables in .local/bin).
std::wstring sibling_exe(const wchar_t* name) {
    return (std::filesystem::path(evermore::test::exe_dir()) / name).wstring();
}

struct Run {
    bool started = false;
    DWORD exit_code = 0xFFFFFFFF;
    bool window_seen = false;
    bool window_foreground = false;
    bool window_on_screen = false;
};

// A window is visible to the user if it is shown and on a screen.
bool on_screen(HWND hwnd) {
    return IsWindowVisible(hwnd) != FALSE && MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL) != nullptr;
}

BOOL CALLBACK find_window(HWND hwnd, LPARAM lp) {
    auto* ctx = reinterpret_cast<std::pair<DWORD, HWND>*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 64);
    if (pid == ctx->first && std::wstring(cls) == L"anvil_window") {
        ctx->second = hwnd;
        return FALSE;
    }
    return TRUE;
}

// The time limit per process guards against hangs. 15 s was too short under ASan alongside builds
// of other projects (07.12.2026). The limit per test case is higher (tests/main.cpp).
constexpr DWORD kChildLimitMs = 90000;

// Starts evermore.exe with args in background mode (inherits EVERMORE_BACKGROUND), waits up to timeout_ms
// and watches the child process window.
Run run_engine(const std::wstring& args, DWORD timeout_ms) {
    Run r;
    const std::wstring exe = sibling_exe(L"evermore.exe");
    std::wstring line = L"\"" + exe + L"\" " + args;
    std::vector<wchar_t> buf(line.begin(), line.end());
    buf.push_back(0);
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", "1");
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    // Start without activation, including the first time the window is shown (HANDBUCH.md section 18).
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWMINNOACTIVE;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return r;
    r.started = true;
    const DWORD begin = GetTickCount();  // GetTickCount64 requires Vista or later. The difference handles wraparound.
    while (WaitForSingleObject(pi.hProcess, 20) == WAIT_TIMEOUT && GetTickCount() - begin < timeout_ms) {
        std::pair<DWORD, HWND> ctx{pi.dwProcessId, nullptr};
        EnumWindows(find_window, reinterpret_cast<LPARAM>(&ctx));
        if (ctx.second) {
            r.window_seen = true;
            if (GetForegroundWindow() == ctx.second) r.window_foreground = true;
            if (on_screen(ctx.second)) r.window_on_screen = true;
        }
    }
    if (WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) TerminateProcess(pi.hProcess, 99);
    WaitForSingleObject(pi.hProcess, 5000);
    GetExitCodeProcess(pi.hProcess, &r.exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return r;
}

}  // namespace

EVERMORE_TEST(app_options) {
    Options o = parse_options({});
    check(o.error.empty() && !o.background && o.quit_after < 0 && o.rom.empty(), "defaults without arguments");
    o = parse_options({L"-quit", L"1.5"});
    check(o.error.empty() && o.quit_after == 1.5 && o.background, "-quit 1.5 also enables background mode");
    o = parse_options({L"-rom", L"x.sfc", L"-check"});
    check(o.error.empty() && o.rom == L"x.sfc" && o.check_only, "-rom x.sfc -check");
    check(!parse_options({L"-check"}).error.empty(), "-check requires -rom");
    o = parse_options({L"-rom", L"x.sfc", L"-shot", L"a.bmp", L"-shot-at", L"2200"});
    check(o.error.empty() && o.shot_at == 2200 && o.background, "-shot-at 2200 with -shot");
    check(!parse_options({L"-rom", L"x.sfc", L"-shot-at", L"5"}).error.empty(), "-shot-at requires -shot");
    check(!parse_options({L"-rom", L"x.sfc", L"-shot", L"a.bmp", L"-shot-at", L"-1"}).error.empty(),
          "-shot-at accepts values from 0");
    o = parse_options({L"-skipintro", L"off"});
    check(o.error.empty() && o.skip_intro == false, "-skipintro off");
    check(parse_options({L"-skipintro", L"on"}).skip_intro == true, "-skipintro on");
    check(!parse_options({}).skip_intro, "omitted -skipintro leaves the default to main");
    check(!parse_options({L"-skipintro", L"x"}).error.empty(), "-skipintro accepts on or off");
    check(!parse_options({L"-quit", L"abc"}).error.empty(), "-quit requires a number");
    check(!parse_options({L"-fullscreen"}).error.empty(), "unknown options are errors");
    check(parse_options({L"-background"}).background, "-background");
    o = parse_options({L"-mode", L"exclusive", L"-borders", L"black", L"-integer", L"off"});
    check(o.error.empty() && o.mode == DisplayMode::Exclusive && o.border == BorderMode::Black && !o.integer_scale,
          "-mode exclusive -borders black -integer off");
    check(!parse_options({}).mode && parse_options({}).integer_scale,
          "omitted -mode uses the saved mode and integer scaling");
    check(!parse_options({L"-mode", L"full"}).error.empty(), "-mode rejects unknown values");
    check(!parse_options({L"-integer", L"1"}).error.empty(), "-integer accepts on or off");
    check(parse_options({}).renderer == "auto" && parse_options({L"-renderer", L"gdi"}).renderer == "gdi",
          "-renderer defaults to auto");
    check(!parse_options({L"-renderer", L"vulkan"}).error.empty(), "-renderer accepts auto, d3d9 or gdi");
    for (DisplayMode m : {DisplayMode::Window, DisplayMode::Borderless, DisplayMode::Exclusive})
        check(parse_display_mode(display_mode_name(m)) == m, "mode name round trip");
}

EVERMORE_TEST(app_options_iterate) {
    const Options none = parse_options({});
    check(none.goto_frame < 0 && none.shots.empty() && none.load.empty() && none.speed == 1 && none.keys_file.empty(),
          "defaults: no jump, no frame sequence, speed 1");
    Options o = parse_options({L"-rom", L"x.sfc", L"-goto", L"3000", L"-load", L"4", L"-speed", L"16", L"-keys",
                               L"@C:\\Ordner mit Umlaut ä\\k.txt"});
    check(o.error.empty() && o.goto_frame == 3000 && o.load == L"4" && o.speed == 16 && o.keys.empty() &&
              o.keys_file == L"C:\\Ordner mit Umlaut ä\\k.txt" && !o.background,
          "-goto -load -speed -keys @file (path preserved), background mode off");
    o = parse_options({L"-rom", L"x.sfc", L"-shot", L"a.bmp", L"-shots", L"200,70,200,100"});
    check(o.error.empty() && o.shots == std::vector<int>{70, 100, 200} && o.background,
          "-shots: ascending, no duplicates, background mode on");
    check(shot_file(L"x\\a.BMP", 70) == L"x\\a-70.bmp" && shot_file(L"a", 5) == L"a-5.bmp", "<name>-<frame>.bmp");
    const std::vector<std::vector<std::wstring>> bad = {
        {L"-rom", L"x", L"-shots", L"1,2"},
        {L"-rom", L"x", L"-shot", L"a", L"-shots", L"1,,2"},
        {L"-rom", L"x", L"-shot", L"a", L"-shots", L"1,x"},
        {L"-rom", L"x", L"-shot", L"a", L"-shots", L"1", L"-shot-at", L"2"},
        {L"-rom", L"x", L"-goto", L"-1"},
        {L"-rom", L"x", L"-speed", L"3"},
        {L"-rom", L"x", L"-keys", L"@"},
        {L"-rom", L"x", L"-shot", L"a", L"-goto", L"5"},
        {L"-rom", L"x", L"-shot", L"a", L"-load", L"1"},
        {L"-goto", L"5"},
        {L"-load", L"1"},
        {L"-keys", L"@a.txt"},
    };
    for (std::size_t i = 0; i < bad.size(); ++i)
        check(!parse_options(bad[i]).error.empty(), "rejected case " + std::to_string(i));
    check(parse_options({L"-help"}).help && std::string(usage_text()).find("-goto") != std::string::npos, "-help");
}

// Showcase values at their boundaries.
EVERMORE_TEST(app_options_showcase_limits) {
    const auto parse = [](const wchar_t* name, const wchar_t* value) {
        return parse_options({L"-rom", L"x", L"-showcase", name, value});
    };
    for (const wchar_t* ok : {L"-32768,-32768,64,64", L"32767,32767,16384,16384", L"0,0,640,560"})
        check(parse(L"-showcase-window", ok).error.empty(), "-showcase-window " + narrow(ok));
    for (const wchar_t* bad : {L"-32769,0,64,64", L"0,32768,64,64", L"0,0,63,64", L"0,0,64,16385", L"0,0,64",
                               L"0,0,64,64,1", L"a,0,64,64", L"0,0,64,", L""})
        check(!parse(L"-showcase-window", bad).error.empty(), "rejected: -showcase-window " + narrow(bad));
    check(parse(L"-showcase-speed", L"1").showcase_speed == 1 &&
              parse(L"-showcase-speed", L"128").showcase_speed == 128 &&
              parse(L"-showcase-speed", L"max").showcase_speed == evermore::autopilot::kShowcaseUnlocked,
          "-showcase-speed accepts 1, 128 and max");
    for (const wchar_t* bad : {L"0", L"129", L"-1", L"2x", L""})
        check(!parse(L"-showcase-speed", bad).error.empty(), "rejected: -showcase-speed " + narrow(bad));
    check(!parse_options({L"-rom", L"x", L"-showcase-sound"}).error.empty(), "-showcase-sound requires -showcase");
    check(!parse_options({L"-showcase"}).error.empty(), "-showcase without -rom");
    check(!parse_options({L"-rom", L"x", L"-showcase", L"-load", L"1"}).error.empty(), "-showcase with -load");
    check(!parse_options({L"-rom", L"x", L"-autopilot", L"r", L"-goto", L"5"}).error.empty(), "-autopilot with -goto");
    check(!parse_options({L"-rom", L"x", L"-showcase-hold"}).error.empty(), "-showcase-hold requires -showcase");
    check(!parse_options({L"-rom", L"x", L"-showcase-nomusic"}).error.empty(), "-showcase-nomusic alone");
    check(parse_options({L"-rom", L"x", L"-showcase-record", L"a.mp4", L"-showcase-nomusic"}).showcase_nomusic,
          "-showcase-nomusic for a video");
    check(parse_options({L"-rom", L"x", L"-showcase", L"-showcase-hold"}).showcase_hold, "-showcase-hold");
}

EVERMORE_TEST(app_options_engine_switch_values) {
    check(!parse_options({L"-lang", L"latin"}).error.empty(), "-lang accepts only listed languages");
    check(!parse_options({L"-menukey", L""}).error.empty() && parse_options({}).menu_key.empty(), "empty -menukey");
    check(!parse_options({}).wide && !parse_options({}).hud_edges && !parse_options({L"-wide", L"1"}).error.empty() &&
              !parse_options({L"-hud", L"left"}).error.empty(),
          "-wide and -hud accept only listed values");
    check(parse_options({L"-uiscale", L"3"}).ui_scale == 3 && parse_options({}).ui_scale == 1 &&
              !parse_options({L"-uiscale", L"5"}).error.empty() && !parse_options({L"-uiscale", L"0"}).error.empty(),
          "-uiscale accepts 1 to 4");
    check(parse_options({L"-godmode", L"on"}).god_mode && !parse_options({}).god_mode &&
              parse_options({L"-cheats", L"on"}).cheats && !parse_options({L"-cheats", L"off"}).cheats,
          "-godmode and -cheats on and off");
    check(parse_options({L"-godmode", L"yes"}).error == L"-godmode expects on or off" &&
              parse_options({L"-cheats", L"1"}).error == L"-cheats expects on or off",
          "-godmode and -cheats name themselves in the error");
}

EVERMORE_TEST(app_starts_invisible_and_quits) {
    // M0 acceptance criterion: the empty window starts out of sight (in the background, never in the foreground)
    // and exits on its own.
    const Run r = run_engine(L"-quit 1", kChildLimitMs);
    check(r.started, "started evermore.exe beside evermore_test.exe");
    check(r.exit_code == 0, "expected exit code 0, got " + std::to_string(r.exit_code));
    check(r.window_seen, "found the engine window");
    check(!r.window_foreground, "the engine window never enters the foreground");
    check(!r.window_on_screen, "the engine window is off-screen");
}

EVERMORE_TEST(app_rom_exit_codes) {
    check(run_engine(L"-rom \"Z:\\missing.sfc\" -check", kChildLimitMs).exit_code == 3, "missing ROM: exit code 3");
    check(run_engine(L"-unknown", kChildLimitMs).exit_code == 1, "invalid option: exit code 1");
}

EVERMORE_TEST_DATA(app_rom_check_europe) {
    const std::wstring eu = evermore::test::rom_file(rom_dir).wstring();
    check(run_engine(L"-rom \"" + eu + L"\" -check", kChildLimitMs).exit_code == 0, "Europe ROM: exit code 0");
}

EVERMORE_TEST_DATA(app_shots_series_like_single_shots) {
    // One -shots run yields the same images as separate -shot-at runs, with inputs from -keys @file.
    const auto dir =
        std::filesystem::path(evermore::test::exe_dir()) / ("test-shots-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::ofstream(dir / "keys.txt") << "2152:Enter:2\n2300:Up\n2310:S\n";
    const std::wstring common = L"-rom \"" + evermore::test::rom_file(rom_dir).wstring() + L"\" -keys \"@" +
                                (dir / "keys.txt").wstring() + L"\" ";
    const Run series =
        run_engine(common + L"-shots 2400,1900 -shot \"" + (dir / "s.bmp").wstring() + L"\"", kChildLimitMs);
    check(series.exit_code == 0, "-shots: expected exit code 0, got " + std::to_string(series.exit_code));
    std::vector<Image> pictures;
    for (const int frame : {1900, 2400}) {
        const auto single = dir / ("one-" + std::to_string(frame) + ".bmp");
        check(run_engine(common + L"-shot-at " + std::to_wstring(frame) + L" -shot \"" + single.wstring() + L"\"",
                         kChildLimitMs)
                      .exit_code == 0,
              "-shot-at " + std::to_string(frame) + ": exit code 0");
        Image a, b;
        check(load_bmp(single.wstring(), a) && load_bmp((dir / ("s-" + std::to_string(frame) + ".bmp")).wstring(), b) &&
                  a.width == b.width && a.pixels == b.pixels,
              "frame " + std::to_string(frame) + " from -shots matches -shot-at");
        pictures.push_back(a);
    }
    check(pictures[0].pixels != pictures[1].pixels, "the two images differ");
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST_DATA(app_shots_never_skip_or_go_back) {
    const auto dir =
        std::filesystem::path(evermore::test::exe_dir()) / ("test-shot-skip-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const std::wstring common = L"-rom \"" + evermore::test::rom_file(rom_dir).wstring() + L"\" ";
    const auto shot = [&](const std::wstring& args, const wchar_t* name) {
        return run_engine(common + args + L" -shot \"" + (dir / name).wstring() + L"\"", kChildLimitMs).exit_code;
    };
    // Frame 1900 precedes "Press START" (frame 2121). The movie must play through even with -skipintro on.
    check(shot(L"-shot-at 1900", L"plain.bmp") == 0 && shot(L"-skipintro on -shot-at 1900", L"skip.bmp") == 0 &&
              shot(L"-skipintro on -shots 1900", L"series.bmp") == 0,
          "three captures of frame 1900");
    Image plain, skipped, series;
    check(load_bmp((dir / "plain.bmp").wstring(), plain) && load_bmp((dir / "skip.bmp").wstring(), skipped) &&
              load_bmp((dir / "series-1900.bmp").wstring(), series) && skipped.pixels == plain.pixels &&
              series.pixels == plain.pixels,
          "-skipintro on leaves -shot-at and -shots unchanged");
    check(shot(L"-goto 2000 -shot-at 1000", L"back.bmp") == 1 && !std::filesystem::exists(dir / "back.bmp"),
          "-shot-at before the current frame: exit code 1, no file");
    check(shot(L"-goto 2000 -shots 1000,2100", L"backs.bmp") == 1 && !std::filesystem::exists(dir / "backs-1000.bmp"),
          "-shots before the current frame: exit code 1, no image for that frame number");
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST_DATA(app_goto_then_runs_in_window) {
    // -goto fast-forwards headlessly, then the game continues in a window (unattended here with -quit).
    const Run r = run_engine(
        L"-rom \"" + evermore::test::rom_file(rom_dir).wstring() + L"\" -goto 1000 -speed 4 -quit 1", kChildLimitMs);
    check(r.exit_code == 0 && r.window_seen && !r.window_foreground,
          "-goto 1000 -quit 1: expected exit code 0 and a background window, got " + std::to_string(r.exit_code));
}

EVERMORE_TEST_DATA(app_rom_check_usa) {
    const std::wstring us = evermore::test::rom_file(rom_dir, kUsaRomName).wstring();
    if (GetFileAttributesW(us.c_str()) == INVALID_FILE_ATTRIBUTES) return skip("keine US-ROM im ROM-Ordner");
    check(run_engine(L"-rom \"" + us + L"\" -check", kChildLimitMs).exit_code == 2,
          "US ROM still rejected: exit code 2");
}

namespace {

struct LauncherRun {
    DWORD exit_code = 0xFFFFFFFF;
    bool window_seen = false;
    bool window_foreground = false;
    bool window_visible = false;
};

BOOL CALLBACK find_launcher(HWND hwnd, LPARAM lp) {
    auto* ctx = reinterpret_cast<std::pair<DWORD, HWND>*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 64);
    if (pid == ctx->first && std::wstring(cls) == L"anvil_launcher") {  // window class of anvil::launcher_ui
        ctx->second = hwnd;
        return FALSE;
    }
    return TRUE;
}

LauncherRun run_launcher(const std::wstring& args) {
    LauncherRun r;
    const std::wstring exe = sibling_exe(L"re-evermore-launcher.exe");
    std::wstring line = L"\"" + exe + L"\" " + args;
    std::vector<wchar_t> buf(line.begin(), line.end());
    buf.push_back(0);
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", "1");
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWMINNOACTIVE;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return r;
    const DWORD begin = GetTickCount();
    while (WaitForSingleObject(pi.hProcess, 20) == WAIT_TIMEOUT && GetTickCount() - begin < kChildLimitMs) {
        std::pair<DWORD, HWND> ctx{pi.dwProcessId, nullptr};
        EnumWindows(find_launcher, reinterpret_cast<LPARAM>(&ctx));
        if (ctx.second) {
            r.window_seen = true;
            if (GetForegroundWindow() == ctx.second) r.window_foreground = true;
            if (IsWindowVisible(ctx.second)) r.window_visible = true;
        }
    }
    if (WaitForSingleObject(pi.hProcess, 0) == WAIT_TIMEOUT) TerminateProcess(pi.hProcess, 99);
    WaitForSingleObject(pi.hProcess, 5000);
    GetExitCodeProcess(pi.hProcess, &r.exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return r;
}

}  // namespace

EVERMORE_TEST(launcher_starts_invisible_and_quits) {
    const LauncherRun r = run_launcher(L"-quit 1");
    check(r.exit_code == 0, "launcher: expected exit code 0, got " + std::to_string(r.exit_code));
    check(r.window_seen, "launcher: window found");
    check(!r.window_foreground, "launcher: window never enters the foreground");
    check(!r.window_visible, "launcher: window is invisible");
}

EVERMORE_TEST_DATA(launcher_plays_room) {
    // With a valid ROM, -play starts the engine (in background mode with -quit 1) and exits with 0.
    // With a missing ROM, no engine starts and the exit code is 3 (no usable ROM).
    const std::wstring eu = evermore::test::rom_file(rom_dir).wstring();
    const std::filesystem::path map = std::filesystem::path(evermore::test::exe_dir()) / "launcher-room.bmp";
    std::filesystem::remove(map);
    const LauncherRun ok =
        run_launcher(L"-play -set -room=3 -set \"-shot=" + map.wstring() + L"\" -rom \"" + eu + L"\"");
    check(ok.exit_code == 0,
          "launcher -play with Europe ROM: expected exit code 0, got " + std::to_string(ok.exit_code));
    check(std::filesystem::exists(map), "the engine rendered the selected map");
    std::filesystem::remove(map);
    const LauncherRun bad = run_launcher(L"-play -rom \"Z:\\missing.sfc\"");
    check(bad.exit_code == 3,
          "launcher -play without a ROM: expected exit code 3, got " + std::to_string(bad.exit_code));
}

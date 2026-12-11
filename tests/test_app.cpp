// evermore.exe als Ganzes: Kommandozeile und ein echter Start im Hintergrundmodus, unsichtbar für den Benutzer.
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
#include "settings.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

constexpr char kUsaRomName[] = "Secret of Evermore (USA).sfc";

// Programm neben evermore_test.exe (tools/build.ps1 legt alle Exe in .local/bin).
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

// Sichtbar für den Benutzer: gezeigt und auf einem Bildschirm.
bool on_screen(HWND hwnd) {
    return IsWindowVisible(hwnd) != FALSE && MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL) != nullptr;
}

BOOL CALLBACK find_window(HWND hwnd, LPARAM lp) {
    auto* ctx = reinterpret_cast<std::pair<DWORD, HWND>*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 64);
    if (pid == ctx->first && std::wstring(cls) == L"re-evermore") {
        ctx->second = hwnd;
        return FALSE;
    }
    return TRUE;
}

// Zeitgrenze je gestartetem Programm: nur Schutz vor Hängern, kein Leistungsmaß. 15 s rissen unter ASan neben Builds
// anderer Projekte (07.12.2026); darüber liegt die Grenze je Testfall (tests/main.cpp).
constexpr DWORD kChildLimitMs = 90000;

// Startet evermore.exe mit args im Hintergrundmodus (erbt EVERMORE_BACKGROUND), wartet höchstens timeout_ms und
// beobachtet dabei das Fenster des Kindprozesses.
Run run_engine(const std::wstring& args, DWORD timeout_ms) {
    Run r;
    const std::wstring exe = sibling_exe(L"evermore.exe");
    std::wstring line = L"\"" + exe + L"\" " + args;
    std::vector<wchar_t> buf(line.begin(), line.end());
    buf.push_back(0);
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", "1");
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    // Auch der Start selbst ohne Aktivierung (HANDBUCH.md Abschnitt 18, Falle beim ersten Zeigen).
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWMINNOACTIVE;
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return r;
    r.started = true;
    const DWORD begin = GetTickCount();  // GetTickCount64 gibt es erst ab Vista; die Differenz verträgt den Überlauf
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
    check(o.error.empty() && !o.background && o.quit_after < 0 && o.rom.empty(), "ohne Argumente: Vorgaben");
    o = parse_options({L"-quit", L"1.5"});
    check(o.error.empty() && o.quit_after == 1.5 && o.background, "-quit 1.5 setzt auch den Hintergrundmodus");
    o = parse_options({L"-rom", L"x.sfc", L"-check"});
    check(o.error.empty() && o.rom == L"x.sfc" && o.check_only, "-rom x.sfc -check");
    check(!parse_options({L"-check"}).error.empty(), "-check ohne -rom ist ein Fehler");
    o = parse_options({L"-rom", L"x.sfc", L"-shot", L"a.bmp", L"-shot-at", L"2200"});
    check(o.error.empty() && o.shot_at == 2200 && o.background, "-shot-at 2200 mit -shot");
    check(!parse_options({L"-rom", L"x.sfc", L"-shot-at", L"5"}).error.empty(), "-shot-at ohne -shot ist ein Fehler");
    check(!parse_options({L"-rom", L"x.sfc", L"-shot", L"a.bmp", L"-shot-at", L"-1"}).error.empty(),
          "-shot-at nur ab 0");
    o = parse_options({L"-skipintro", L"off"});
    check(o.error.empty() && o.skip_intro == false, "-skipintro off");
    check(parse_options({L"-skipintro", L"on"}).skip_intro == true, "-skipintro on");
    check(!parse_options({}).skip_intro, "ohne -skipintro: kein Wert (Standard entscheidet main)");
    check(!parse_options({L"-skipintro", L"x"}).error.empty(), "-skipintro nur on oder off");
    check(!parse_options({L"-quit", L"abc"}).error.empty(), "-quit ohne Zahl ist ein Fehler");
    check(!parse_options({L"-fullscreen"}).error.empty(), "unbekannte Option ist ein Fehler");
    check(parse_options({L"-background"}).background, "-background");
    o = parse_options({L"-mode", L"exclusive", L"-borders", L"black", L"-integer", L"off"});
    check(o.error.empty() && o.mode == DisplayMode::Exclusive && o.border == BorderMode::Black && !o.integer_scale,
          "-mode exclusive -borders black -integer off");
    check(!parse_options({}).mode && parse_options({}).integer_scale, "ohne -mode: gespeicherter Modus, ganzzahlig");
    check(!parse_options({L"-mode", L"full"}).error.empty(), "-mode mit unbekanntem Wert ist ein Fehler");
    check(!parse_options({L"-integer", L"1"}).error.empty(), "-integer nur on oder off");
    check(parse_options({}).renderer == "auto" && parse_options({L"-renderer", L"gdi"}).renderer == "gdi",
          "-renderer, Vorgabe auto");
    check(!parse_options({L"-renderer", L"vulkan"}).error.empty(), "-renderer nur auto, d3d9 oder gdi");
    for (DisplayMode m : {DisplayMode::Window, DisplayMode::Borderless, DisplayMode::Exclusive})
        check(parse_display_mode(display_mode_name(m)) == m, "Modusname hin und zurück");
}

EVERMORE_TEST(app_options_iterate) {
    const Options none = parse_options({});
    check(none.goto_frame < 0 && none.shots.empty() && none.load.empty() && none.speed == 1 && none.keys_file.empty(),
          "ohne Schalter: kein Sprung, keine Bildreihe, Tempo 1");
    Options o = parse_options({L"-rom", L"x.sfc", L"-goto", L"3000", L"-load", L"4", L"-speed", L"16", L"-keys",
                               L"@C:\\Ordner mit Umlaut ä\\k.txt"});
    check(o.error.empty() && o.goto_frame == 3000 && o.load == L"4" && o.speed == 16 && o.keys.empty() &&
              o.keys_file == L"C:\\Ordner mit Umlaut ä\\k.txt" && !o.background,
          "-goto -load -speed -keys @datei (Pfad unverändert), ohne Hintergrundmodus");
    o = parse_options({L"-rom", L"x.sfc", L"-shot", L"a.bmp", L"-shots", L"200,70,200,100"});
    check(o.error.empty() && o.shots == std::vector<int>{70, 100, 200} && o.background,
          "-shots: aufsteigend, ohne Doppelte, im Hintergrund");
    check(shot_file(L"x\\a.BMP", 70) == L"x\\a-70.bmp" && shot_file(L"a", 5) == L"a-5.bmp", "<name>-<bild>.bmp");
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
        check(!parse_options(bad[i]).error.empty(), "abgelehnt: Fall " + std::to_string(i));
    check(parse_options({L"-help"}).help && std::string(usage_text()).find("-goto") != std::string::npos, "-help");
}

namespace {

// Die Kommandozeile des Launchers so zerlegt, wie Windows sie der Engine gibt.
std::vector<std::wstring> split_args(const std::wstring& line) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW((L"evermore.exe" + line).c_str(), &argc);
    std::vector<std::wstring> args;
    for (int i = 1; argv && i < argc; ++i) args.emplace_back(argv[i]);
    // NOLINTNEXTLINE(bugprone-multi-level-implicit-pointer-conversion): LocalFree nimmt void*.
    LocalFree(argv);
    return args;
}

// Kommandozeile des Launchers an die Engine; die Argumente sammeln sich in seen (Abdeckung der Schaltertabelle).
Options accept(const launcher::Settings& st, std::vector<std::wstring>& seen) {
    const std::vector<std::wstring> args = split_args(launcher::engine_args(L"x.sfc", st));
    seen.insert(seen.end(), args.begin(), args.end());
    return parse_options(args);
}

// -autopilot und das Schaufenster spielen ab dem Einschalten: gemerkte Einstiege gehen dabei nicht mit.
void check_language_switch(std::vector<std::wstring>& seen) {
    launcher::Settings german;
    german.language = 1;
    check(accept(german, seen).lang == "german" && !parse_options({L"-lang", L"latin"}).error.empty(),
          "Reiter Game angekommen: -lang german; nur die Sprachen der Liste");
}

void check_autopilot_switches(std::vector<std::wstring>& seen) {
    launcher::Settings fly;
    fly.autopilot = L"C:\\Meine Spiele\\route";
    fly.shot = L"a.bmp";
    const Options a = accept(fly, seen);
    check(a.error.empty() && a.autopilot == fly.autopilot && a.background && !a.god_mode,
          "-autopilot angekommen, im Hintergrund");
    launcher::Settings video;
    video.showcase_record = L"C:\\Meine Spiele\\lauf.mp4";
    const Options v = accept(video, seen);
    check(v.error.empty() && v.showcase_record == video.showcase_record && v.background,
          "-showcase-record angekommen, im Hintergrund");
    launcher::Settings watch;
    watch.showcase = watch.showcase_sound = watch.showcase_hold = true;
    watch.showcase_window = L"-1280,0,640,560";
    watch.showcase_speed = L"4";
    const Options w = accept(watch, seen);
    check(w.error.empty() && w.showcase && w.showcase_window == Rect{-1280, 0, 640, 560} && w.showcase_speed == 4 &&
              w.showcase_sound && w.showcase_hold && !w.background,
          "-showcase mit Kachel, Tempo, Ton und offenem Ende angekommen, ohne Hintergrundmodus");
    watch.room = 3;
    watch.start = L"72-erste-spielbare-karte";
    watch.goto_frame = 5;
    watch.keys_file = L"k.txt";
    watch.load = 1;
    watch.sram = L"a.srm";
    watch.shot_at = 7;
    watch.shots = L"1,2";
    const Options kept = parse_options(split_args(launcher::engine_args(L"x.sfc", watch)));
    check(kept.error.empty() && kept.showcase && !kept.room && kept.goto_frame < 0 && kept.load.empty(),
          "gemerkte Einstiege lassen den Start nicht scheitern");
}

}  // namespace

EVERMORE_TEST(launcher_switches_accepted) {
    // Alle Schalter, die der Launcher an die Engine gibt (launcher/settings.cpp), nimmt die Engine an.
    launcher::Settings st;
    st.hz = 1;
    st.mode = 2;
    st.borders = 1;
    st.integer = false;
    st.menu_key = L"F11";
    st.wide = false;
    st.hud = 1;
    st.ui_scale = 3;
    st.renderer = 1;
    st.room = 3;
    st.start = L"72-erste-spielbare-karte";
    st.goto_frame = 18500;
    st.keys_file = L"C:\\Meine Spiele\\keys boy.txt";
    st.speed = 3;
    st.load = 9;
    st.sram = L"C:\\Meine Spiele\\stand.srm";
    st.shot = L"C:\\Meine Spiele\\bild.bmp";
    st.shot_at = 3450;
    st.quit = L"2.5";
    st.background = st.god_mode = true;
    std::vector<std::wstring> seen;
    const Options o = accept(st, seen);
    check(o.error.empty(), "keine Meldung der Engine");
    check(o.sram == st.sram && o.shot == st.shot && o.shot_at == 3450 && o.quit_after == 2.5 && o.background,
          "Spielstände und Aufnahme angekommen: -sram -shot -shot-at -quit -background");
    check(o.logic_hz == 50 && o.mode == DisplayMode::Borderless && o.border == BorderMode::Black && !o.integer_scale &&
              o.renderer == "gdi" && o.skip_intro == true && o.god_mode,
          "Reiter Game und Graphics angekommen, -godmode");
    check(o.menu_key == "F11" && parse_options({}).menu_key.empty() && !parse_options({L"-menukey", L""}).error.empty(),
          "Reiter Controls angekommen: -menukey");
    check(o.wide == false && o.hud_edges == false && !parse_options({}).wide && !parse_options({}).hud_edges &&
              !parse_options({L"-wide", L"1"}).error.empty() && !parse_options({L"-hud", L"left"}).error.empty(),
          "Reiter Graphics angekommen: -wide off, -hud center; nur die Werte der Liste");
    check(o.ui_scale == 3, "Reiter Graphics angekommen: -uiscale 3");
    check(parse_options({L"-uiscale", L"3"}).ui_scale == 3 && parse_options({}).ui_scale == 1 &&
              !parse_options({L"-uiscale", L"5"}).error.empty() && !parse_options({L"-uiscale", L"0"}).error.empty(),
          "-uiscale 1 bis 4");
    check(o.room == 3 && o.start == "72-erste-spielbare-karte" && o.goto_frame == 18500 &&
              o.keys_file == st.keys_file && o.speed == debug::kSpeeds[3] && o.load == L"9",
          "Reiter Developer angekommen: -room -start -goto -keys @ -speed -load");
    // -shots schließt -shot-at aus, und beim Aufnehmen der ganzen Karte gibt es weder -goto noch -load.
    launcher::Settings series;
    series.shot = L"a.bmp";
    series.shots = L"70,100";
    const Options s = accept(series, seen);
    check(s.error.empty() && s.shots == std::vector<int>{70, 100}, "-shots angekommen");
    check_autopilot_switches(seen);
    check_language_switch(seen);
    std::string missing;
    for (const launcher::SwitchControl& c : launcher::kSwitchControls)
        if (std::find(seen.begin(), seen.end(), c.name) == seen.end()) missing += " " + narrow(c.name);
    check(missing.empty(), "jeder Schalter der Tabelle geht an die Engine" + missing);
    const Options d = parse_options(split_args(launcher::engine_args(L"x.sfc", launcher::Settings{})));
    check(d.error.empty() && !d.room && d.start.empty() && d.goto_frame < 0 && d.keys_file.empty() && d.speed == 1 &&
              d.load.empty() && !d.mode && !d.god_mode,
          "Vorgaben des Launchers: kein Sprung, Tempo 1");
}

// Die Zahlen des Schaufensters an ihren Grenzen.
EVERMORE_TEST(app_options_showcase_limits) {
    const auto parse = [](const wchar_t* name, const wchar_t* value) {
        return parse_options({L"-rom", L"x", L"-showcase", name, value});
    };
    for (const wchar_t* ok : {L"-32768,-32768,64,64", L"32767,32767,16384,16384", L"0,0,640,560"})
        check(parse(L"-showcase-window", ok).error.empty(), "-showcase-window " + narrow(ok));
    for (const wchar_t* bad : {L"-32769,0,64,64", L"0,32768,64,64", L"0,0,63,64", L"0,0,64,16385", L"0,0,64",
                               L"0,0,64,64,1", L"a,0,64,64", L"0,0,64,", L""})
        check(!parse(L"-showcase-window", bad).error.empty(), "abgelehnt: -showcase-window " + narrow(bad));
    check(parse(L"-showcase-speed", L"1").showcase_speed == 1 &&
              parse(L"-showcase-speed", L"128").showcase_speed == 128 &&
              parse(L"-showcase-speed", L"max").showcase_speed == evermore::autopilot::kShowcaseUnlocked,
          "-showcase-speed 1, 128 und max");
    for (const wchar_t* bad : {L"0", L"129", L"-1", L"2x", L""})
        check(!parse(L"-showcase-speed", bad).error.empty(), "abgelehnt: -showcase-speed " + narrow(bad));
    check(!parse_options({L"-rom", L"x", L"-showcase-sound"}).error.empty(), "-showcase-sound ohne -showcase");
    check(!parse_options({L"-showcase"}).error.empty(), "-showcase ohne -rom");
    check(!parse_options({L"-rom", L"x", L"-showcase", L"-load", L"1"}).error.empty(), "-showcase mit -load");
    check(!parse_options({L"-rom", L"x", L"-autopilot", L"r", L"-goto", L"5"}).error.empty(), "-autopilot mit -goto");
    check(!parse_options({L"-rom", L"x", L"-showcase-hold"}).error.empty(), "-showcase-hold ohne -showcase");
    check(parse_options({L"-rom", L"x", L"-showcase", L"-showcase-hold"}).showcase_hold, "-showcase-hold");
}

EVERMORE_TEST(launcher_escapes_values) {
    // Backslash am Ende, Anführungszeichen und beides zusammen kommen unverändert bei der Engine an
    // (CommandLineToArgvW-Regeln, platform/win32_util quote_argument).
    const std::wstring rom = L"C:\\Spiele mit Leerzeichen\\";
    launcher::Settings st;
    st.start = L"a\\\"b";
    st.keys_file = L"C:\\k\\\\";
    st.sram = L"er sagt \"hallo\".srm";
    st.shot = L"\\\\server\\freigabe\\";
    st.shot_at = 5;
    const Options o = parse_options(split_args(launcher::engine_args(rom, st)));
    check(o.error.empty(), "keine Meldung der Engine");
    check(o.rom == rom, "-rom mit Backslash am Ende");
    check(o.start == "a\\\"b" && o.keys_file == st.keys_file && o.sram == st.sram && o.shot == st.shot,
          "-start, -keys @, -sram, -shot unverändert");
    check(o.shot_at == 5 && o.skip_intro == true && o.speed == 1, "die Schalter danach sind nicht verschluckt");
}

EVERMORE_TEST(app_starts_invisible_and_quits) {
    // Fertig-Kriterium von M0: das leere Fenster startet im Test unsichtbar für den Benutzer (hinten, nie im
    // Vordergrund) und beendet sich selbst.
    const Run r = run_engine(L"-quit 1", kChildLimitMs);
    check(r.started, "evermore.exe neben evermore_test.exe gestartet");
    check(r.exit_code == 0, "Exitcode 0, ist " + std::to_string(r.exit_code));
    check(r.window_seen, "Fenster der Engine gefunden");
    check(!r.window_foreground, "Fenster der Engine nie im Vordergrund");
    check(!r.window_on_screen, "Fenster der Engine auf keinem Bildschirm");
}

EVERMORE_TEST(app_rom_exit_codes) {
    check(run_engine(L"-rom \"Z:\\missing.sfc\" -check", kChildLimitMs).exit_code == 3, "fehlende ROM: Exitcode 3");
    check(run_engine(L"-unknown", kChildLimitMs).exit_code == 1, "falsche Option: Exitcode 1");
}

namespace {
// Startet re-evermore-setup.exe still; nur Aufrufe, die ablehnen und nichts installieren (sonst fasst der Test
// Startmenü und Apps-Einträge des Benutzers an).
DWORD run_setup(const std::wstring& args) {
    const std::wstring exe = sibling_exe(L"re-evermore-setup.exe");
    std::wstring line = L"\"" + exe + L"\" " + args;
    std::vector<wchar_t> buf(line.begin(), line.end());
    buf.push_back(0);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
        return 0xFFFFFFFF;
    if (WaitForSingleObject(pi.hProcess, kChildLimitMs) == WAIT_TIMEOUT) TerminateProcess(pi.hProcess, 99);
    DWORD code = 0xFFFFFFFF;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}
}  // namespace

// Das Setup bringt LICENSE, NOTICE und die Hinweise zum fremden Code mit (setup/CMakeLists.txt, Kennungen 2002-2004).
EVERMORE_TEST(setup_carries_license_texts) {
    const HMODULE setup =
        LoadLibraryExW(sibling_exe(L"re-evermore-setup.exe").c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    check(setup != nullptr, "Setup als Datei geladen");
    if (!setup) return;
    const std::pair<int, std::string_view> texts[] = {
        {2002, "Apache License"}, {2003, "keep this notice"}, {2004, "ares team"}};
    for (const auto& [id, needle] : texts) {
        const HRSRC found = FindResourceW(setup, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));  // RT_RCDATA
        const HGLOBAL res = found ? LoadResource(setup, found) : nullptr;
        const char* data = res ? static_cast<const char*>(LockResource(res)) : nullptr;
        check(data && std::string_view(data, SizeofResource(setup, found)).find(needle) != std::string_view::npos,
              "Lizenztext " + std::to_string(id) + " im Setup");
    }
    FreeLibrary(setup);
}

EVERMORE_TEST(setup_rejects_bad_roms) {
    check(run_setup(L"/S /rom \"Z:\\missing.sfc\"") == 3, "Setup: fehlende ROM ergibt Exitcode 3");
    check(run_setup(L"/S") == 3, "Setup: ohne ROM ergibt Exitcode 3");
    wchar_t dir[MAX_PATH], path[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    GetTempFileNameW(dir, L"evr", 0, path);
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    const char junk[1024] = {1, 2, 3};
    DWORD written = 0;
    WriteFile(f, junk, sizeof(junk), &written, nullptr);
    CloseHandle(f);
    check(run_setup(L"/S /rom \"" + std::wstring(path) + L"\"") == 2, "Setup: unbekannte ROM ergibt Exitcode 2");
    DeleteFileW(path);
}

EVERMORE_TEST_DATA(setup_rejects_unsupported_release) {
    const std::wstring us = evermore::test::rom_file(rom_dir, kUsaRomName).wstring();
    if (GetFileAttributesW(us.c_str()) == INVALID_FILE_ATTRIBUTES) return skip("keine US-ROM im ROM-Ordner");
    check(run_setup(L"/S /rom \"" + us + L"\"") == 2, "Setup: US-ROM (noch) abgelehnt, Exitcode 2");
}

EVERMORE_TEST_DATA(app_rom_check_europe) {
    const std::wstring eu = evermore::test::rom_file(rom_dir).wstring();
    check(run_engine(L"-rom \"" + eu + L"\" -check", kChildLimitMs).exit_code == 0, "Europa-ROM: Exitcode 0");
}

EVERMORE_TEST_DATA(app_shots_series_like_single_shots) {
    // -shots in einem Lauf liefert dieselben Bilder wie je ein Lauf mit -shot-at, mit Tasten aus -keys @datei.
    const auto dir =
        std::filesystem::path(evermore::test::exe_dir()) / ("test-shots-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::ofstream(dir / "keys.txt") << "2152:Enter:2\n2300:Up\n2310:S\n";
    const std::wstring common = L"-rom \"" + evermore::test::rom_file(rom_dir).wstring() + L"\" -keys \"@" +
                                (dir / "keys.txt").wstring() + L"\" ";
    const Run series =
        run_engine(common + L"-shots 2400,1900 -shot \"" + (dir / "s.bmp").wstring() + L"\"", kChildLimitMs);
    check(series.exit_code == 0, "-shots: Exitcode 0, ist " + std::to_string(series.exit_code));
    std::vector<Image> pictures;
    for (const int frame : {1900, 2400}) {
        const auto single = dir / ("one-" + std::to_string(frame) + ".bmp");
        check(run_engine(common + L"-shot-at " + std::to_wstring(frame) + L" -shot \"" + single.wstring() + L"\"",
                         kChildLimitMs)
                      .exit_code == 0,
              "-shot-at " + std::to_string(frame) + ": Exitcode 0");
        Image a, b;
        check(load_bmp(single.wstring(), a) && load_bmp((dir / ("s-" + std::to_string(frame) + ".bmp")).wstring(), b) &&
                  a.width == b.width && a.pixels == b.pixels,
              "Bild " + std::to_string(frame) + " aus -shots gleich dem aus -shot-at");
        pictures.push_back(a);
    }
    check(pictures[0].pixels != pictures[1].pixels, "die beiden Bilder sind verschieden");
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
    // Bild 1900 liegt vor "Press START" (Bild 2121): mit -skipintro on darf der Film trotzdem nicht springen.
    check(shot(L"-shot-at 1900", L"plain.bmp") == 0 && shot(L"-skipintro on -shot-at 1900", L"skip.bmp") == 0 &&
              shot(L"-skipintro on -shots 1900", L"series.bmp") == 0,
          "drei Aufnahmen von Bild 1900");
    Image plain, skipped, series;
    check(load_bmp((dir / "plain.bmp").wstring(), plain) && load_bmp((dir / "skip.bmp").wstring(), skipped) &&
              load_bmp((dir / "series-1900.bmp").wstring(), series) && skipped.pixels == plain.pixels &&
              series.pixels == plain.pixels,
          "-skipintro on ändert -shot-at und -shots nicht");
    check(shot(L"-goto 2000 -shot-at 1000", L"back.bmp") == 1 && !std::filesystem::exists(dir / "back.bmp"),
          "-shot-at vor dem Stand: Exitcode 1, keine Datei");
    check(shot(L"-goto 2000 -shots 1000,2100", L"backs.bmp") == 1 && !std::filesystem::exists(dir / "backs-1000.bmp"),
          "-shots mit Ziel vor dem Stand: Exitcode 1, kein Bild unter dieser Nummer");
    std::filesystem::remove_all(dir, ec);
}

EVERMORE_TEST_DATA(app_goto_then_runs_in_window) {
    // -goto spielt kopflos vor, danach läuft das Spiel im Fenster weiter (hier unbeaufsichtigt mit -quit).
    const Run r = run_engine(
        L"-rom \"" + evermore::test::rom_file(rom_dir).wstring() + L"\" -goto 1000 -speed 4 -quit 1", kChildLimitMs);
    check(r.exit_code == 0 && r.window_seen && !r.window_foreground,
          "-goto 1000 -quit 1: Exitcode 0, Fenster nie im Vordergrund, ist " + std::to_string(r.exit_code));
}

EVERMORE_TEST_DATA(app_rom_check_usa) {
    const std::wstring us = evermore::test::rom_file(rom_dir, kUsaRomName).wstring();
    if (GetFileAttributesW(us.c_str()) == INVALID_FILE_ATTRIBUTES) return skip("keine US-ROM im ROM-Ordner");
    check(run_engine(L"-rom \"" + us + L"\" -check", kChildLimitMs).exit_code == 2,
          "US-ROM (noch) abgelehnt: Exitcode 2");
}

namespace {

struct LauncherRun {
    DWORD exit_code = 0xFFFFFFFF;
    bool dialog_seen = false;
    bool dialog_foreground = false;
    bool dialog_on_screen = false;
    int controls = -1;  // Bedienelemente der Schaltertabelle, die im gezeigten Dialog da sind
};

int count_controls(HWND dlg) {
    int n = 0;
    for (const launcher::SwitchControl& c : launcher::kSwitchControls) n += GetDlgItem(dlg, c.control) ? 1 : 0;
    return n;
}

BOOL CALLBACK find_dialog(HWND hwnd, LPARAM lp) {
    auto* ctx = reinterpret_cast<std::pair<DWORD, HWND>*>(lp);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 64);
    if (pid == ctx->first && std::wstring(cls) == L"#32770") {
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
        EnumWindows(find_dialog, reinterpret_cast<LPARAM>(&ctx));
        if (ctx.second) {
            r.dialog_seen = true;
            if (GetForegroundWindow() == ctx.second) r.dialog_foreground = true;
            if (on_screen(ctx.second)) r.dialog_on_screen = true;
            // Erst der gezeigte Dialog hat sicher alle Kinder.
            if (IsWindowVisible(ctx.second)) r.controls = count_controls(ctx.second);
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
    check(r.exit_code == 0, "Launcher: Exitcode 0, ist " + std::to_string(r.exit_code));
    check(r.dialog_seen, "Launcher: Dialog gefunden");
    check(!r.dialog_foreground, "Launcher: Dialog nie im Vordergrund");
    check(!r.dialog_on_screen, "Launcher: Dialog auf keinem Bildschirm");
    check(r.controls == static_cast<int>(std::size(launcher::kSwitchControls)),
          "Launcher: jedes Bedienelement der Schaltertabelle im Dialog, gefunden " + std::to_string(r.controls));
}

EVERMORE_TEST_DATA(launcher_plays_room) {
    // -play mit gültiger ROM startet die Engine (im Hintergrundmodus mit -quit 1) und beendet sich mit 0;
    // mit fehlender ROM startet nichts und der Exitcode ist 1.
    const std::wstring eu = evermore::test::rom_file(rom_dir).wstring();
    const LauncherRun ok = run_launcher(L"-play -rom \"" + eu + L"\"");
    check(ok.exit_code == 0, "Launcher -play mit Europa-ROM: Exitcode 0");
    const LauncherRun bad = run_launcher(L"-play -rom \"Z:\\missing.sfc\"");
    check(bad.exit_code == 1, "Launcher -play ohne ROM: Exitcode 1");
}

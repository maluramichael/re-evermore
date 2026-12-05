// evermore.exe: Engine für Secret of Evermore (Stand M0: leeres Fenster, ROM-Prüfung).
//   evermore.exe [-rom <datei>] [-check] [-background] [-quit <s>] [-version]
// Exitcodes: 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt, 3 ROM fehlt oder nicht lesbar.
// Protokoll: evermore.log neben der Exe.
#include <windows.h>
#include <shellapi.h>

#include <chrono>
#include <exception>
#include <string>
#include <vector>

#include "core/background.h"
#include "core/log.h"
#include "options.h"
#include "platform/window.h"
#include "rom/rom_check.h"

using namespace evermore;

namespace {

std::wstring exe_dir() {
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf, n);
    const size_t cut = p.find_last_of(L"\\/");
    return cut == std::wstring::npos ? L"." : p.substr(0, cut);
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// Fehler sichtbar machen: im Hintergrundmodus nur ins Log (keine MessageBox, HANDBUCH.md Abschnitt 18).
void report(const std::string& text) {
    log_line(text);
    if (!background_mode()) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
        std::wstring w(static_cast<size_t>(n), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, w.data(), n);
        MessageBoxW(nullptr, w.c_str(), L"re-evermore", MB_OK | MB_ICONWARNING);
    }
}

int run(const Options& o) {
    if (o.version) {
        log_line("re-evermore " EVERMORE_VERSION);
        return 0;
    }
    if (!o.rom.empty()) {
        const RomCheck c = check_rom_file(o.rom);
        log_line("ROM " + narrow(o.rom) + ": " + describe(c));
        if (c.status == RomStatus::Missing) return report(describe(c)), 3;
        if (c.status != RomStatus::Supported) return report(describe(c)), 2;
        if (o.check_only) return 0;
    }
    Window window(WindowOptions{});
    const auto start = std::chrono::steady_clock::now();
    while (window.pump()) {
        if (o.quit_after >= 0 &&
            std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() >= o.quit_after)
            break;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 16, QS_ALLINPUT);
    }
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args(argv + 1, argv + argc);
    LocalFree(argv);
    const Options o = parse_options(args);
    if (o.background) set_background_mode(true);
    log_open(exe_dir() + L"\\evermore.log");
    log_line("re-evermore " EVERMORE_VERSION);
    if (!o.error.empty()) {
        report("Command line: " + narrow(o.error));
        return 1;
    }
    try {
        return run(o);
    } catch (const std::exception& e) {
        report(std::string("Error: ") + e.what());
        return 1;
    }
}

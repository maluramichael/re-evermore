// evermore.exe: Engine für Secret of Evermore (Stand: Karte über PpuState und eigenen Renderer, ROM-Prüfung).
//   evermore.exe [-rom <datei>] [-room <id>] [-shot <datei.bmp>] [-check] [-background] [-quit <s>] [-version]
//                [-mode window|borderless|exclusive] [-borders blur|black] [-integer on|off]
//                [-renderer d3d11|warp]
// Exitcodes: 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt, 3 ROM fehlt oder nicht lesbar.
// Protokoll: evermore.log neben der Exe. Der Anzeigemodus beim Beenden (Alt+Enter) steht in evermore.ini daneben
// und gilt beim nächsten Start, wenn -mode fehlt.
#include <windows.h>

#include <shellapi.h>  // nach windows.h, braucht dessen Typen

#include <chrono>
#include <exception>
#include <string>
#include <vector>

#include "core/background.h"
#include "core/log.h"
#include "gfx/ppu_render.h"
#include "gfx/room_ppu.h"
#include "options.h"
#include "platform/window.h"
#include "rom/rom_check.h"
#include "world/room.h"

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
    // Karte aus der eigenen Extraktion: ROM einmal lesen und in Room umsetzen, danach zeichnet die Engine nur noch
    // aus diesen Daten (world/room, gfx/room_ppu, gfx/ppu_render). Eine Datendatei auf der Platte folgt mit M1b.
    Image view;
    if (!o.rom.empty()) {
        std::vector<std::uint8_t> rom;
        const RomCheck c = load_rom(o.rom, rom);
        log_line("ROM " + narrow(o.rom) + ": " + describe(c));
        if (c.status == RomStatus::Missing) return report(describe(c)), 3;
        if (c.status != RomStatus::Supported) return report(describe(c)), 2;
        if (o.check_only) return 0;
        const Room room = read_room(rom, o.room);
        rom.clear();
        log_line("room " + std::to_string(room.index) + ": " + std::to_string(room.width) + "x" +
                 std::to_string(room.height) + " cells, " + std::to_string(room.graphics.size()) + " graphics, " +
                 std::to_string(room.stamps.size()) + " stamps");
        if (!o.shot.empty()) {
            const Image whole = draw_room_ppu(room);  // ganze Karte über die PPU, Ausschnitt für Ausschnitt
            if (!save_bmp(whole, o.shot)) return report("Could not write " + narrow(o.shot)), 1;
            log_line("shot: " + narrow(o.shot));
            return 0;
        }
        // Erster Ausschnitt in SNES-Größe, oben links, als PpuState über den eigenen Renderer (Kamera folgt mit M4).
        view = render(room_view_state(room, 0, 0));
    }
    const std::wstring ini = exe_dir() + L"\\evermore.ini";
    wchar_t saved[32] = {};
    GetPrivateProfileStringW(L"display", L"mode", L"window", saved, 32, ini.c_str());
    const DisplayMode mode = o.mode.value_or(parse_display_mode(saved).value_or(DisplayMode::Window));
    WindowOptions wo;
    wo.border = o.border;
    wo.integer_scale = o.integer_scale;
    wo.renderer = o.renderer;
    if (mode != DisplayMode::Window) wo.fullscreen = mode;  // Ziel von Alt+Enter
    Window window(wo);
    if (view.width) window.present(view);  // das Fenster schreibt Gerät (Hardware, WARP oder GDI) ins Protokoll
    window.set_mode(mode);  // nach dem ersten Bild: exklusiv braucht das Gerät; im Hintergrundmodus wirkungslos
    const auto start = std::chrono::steady_clock::now();
    while (window.pump()) {
        if (o.quit_after >= 0 &&
            std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() >= o.quit_after)
            break;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 16, QS_ALLINPUT);
    }
    if (!background_mode())
        WritePrivateProfileStringW(L"display", L"mode", display_mode_name(window.mode()), ini.c_str());
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        log_open(exe_dir() + L"\\evermore.log");
        report("Command line could not be read");
        return 1;
    }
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

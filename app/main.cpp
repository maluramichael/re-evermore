// evermore.exe: Engine für Secret of Evermore (Stand: Szenenablauf vom Logo bis zur ersten Karte, engine/game).
//   evermore.exe [-rom <datei>] [-room <id>] [-shot <datei.bmp>] [-shot-at <bild>] [-check] [-background] [-quit <s>]
//   [-version]
//                [-mode window|borderless|exclusive] [-borders blur|black] [-integer on|off]
//                [-renderer d3d11|warp] [-start <prüfpunkt>] [-hz 50|60] [-sram <datei.srm>] [-keys <liste>]
// Exitcodes: 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt, 3 ROM fehlt oder nicht lesbar.
// Protokoll: evermore.log neben der Exe. Der Anzeigemodus beim Beenden (Alt+Enter) steht in evermore.ini daneben
// und gilt beim nächsten Start, wenn -mode fehlt.
#include <windows.h>

#include <chrono>
#include <exception>
#include <memory>
#include <string>
#include <vector>

#include "core/background.h"
#include "core/log.h"
#include "game/session.h"
#include "gfx/room_ppu.h"
#include "options.h"
#include "platform/win32_util.h"
#include "platform/window.h"
#include "rom/rom_check.h"
#include "world/room.h"

using namespace evermore;

namespace {

// Fehler sichtbar machen: im Hintergrundmodus nur ins Log (keine MessageBox, HANDBUCH.md Abschnitt 18).
void report(const std::string& text) {
    log_line(text);
    if (!background_mode()) MessageBoxW(nullptr, widen(text).c_str(), L"re-evermore", MB_OK | MB_ICONWARNING);
}

int run(const Options& o) {
    if (o.version) {
        log_line("re-evermore " EVERMORE_VERSION);
        return 0;
    }
    // Aus der eigenen Extraktion: ROM einmal lesen und in eigene Daten umsetzen, danach arbeitet die Engine nur
    // noch mit diesen Daten. Eine Datendatei auf der Platte folgt mit M1b.
    std::unique_ptr<game::Session> session;
    if (!o.rom.empty()) {
        std::vector<std::uint8_t> rom;
        const RomCheck c = load_rom(o.rom, rom);
        log_line("ROM " + narrow(o.rom) + ": " + describe(c));
        if (c.status == RomStatus::Missing) return report(describe(c)), 3;
        if (c.status != RomStatus::Supported) return report(describe(c)), 2;
        if (o.check_only) return 0;
        if (!o.shot.empty() && o.shot_at < 0) {
            const Room room = read_room(rom, o.room.value_or(kCathedralRoom));
            const Image whole = draw_room_ppu(room);  // ganze Karte über die PPU, Ausschnitt für Ausschnitt
            if (!save_bmp(whole, o.shot)) return report("Could not write " + narrow(o.shot)), 1;
            log_line("shot: " + narrow(o.shot));
            return 0;
        }
        std::string err;
        // Standard: Film überspringen; unbeaufsichtigte Läufe spielen wie das Original (Tests, Galerie).
        const bool skip_intro = o.skip_intro.value_or(!background_mode());
        session = game::Session::create(
            {std::move(rom), o.rom, o.room, o.start, o.logic_hz, o.sram, o.keys, skip_intro, exe_dir()}, err);
        if (!session) return report(err), 1;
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
    if (session && o.shot_at >= 0) {
        const std::optional<Image> img = session->shoot(window, o.shot_at);
        if (!img || !save_bmp(*img, o.shot)) return report("No shot at frame " + std::to_string(o.shot_at)), 1;
        log_line("shot: " + narrow(o.shot) + " bei Bild " + std::to_string(o.shot_at));
        return 0;
    }
    if (session) window.present(session->picture());  // das Fenster schreibt das Gerät ins Protokoll
    window.set_mode(mode);  // nach dem ersten Bild: exklusiv braucht das Gerät; im Hintergrundmodus wirkungslos
    const auto start = std::chrono::steady_clock::now();
    if (session) session->run(window, o.quit_after);
    while (!session && window.pump()) {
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
    const auto args = command_line_args();
    if (!args) {
        log_open(exe_dir() + L"\\evermore.log");
        report("Command line could not be read");
        return 1;
    }
    const Options o = parse_options(*args);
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

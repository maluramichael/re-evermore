// evermore.exe: Engine für Secret of Evermore (Stand: Szenenablauf vom Logo bis zur ersten Karte, engine/game).
// Alle Schalter: usage_text in options.cpp (evermore.exe -help).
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

// -shot ohne -shot-at und -shots: die ganze Karte über die PPU, Ausschnitt für Ausschnitt.
int shoot_room(const Options& o, const std::vector<std::uint8_t>& rom) {
    const Image whole = draw_room_ppu(read_room(rom, o.room.value_or(kCathedralRoom)));
    if (!save_bmp(whole, o.shot)) return report("Could not write " + narrow(o.shot)), 1;
    log_line("shot: " + narrow(o.shot));
    return 0;
}

// -shot-at (eine Datei) oder -shots (je Bild eine), kopflos und ohne Fenster.
int shoot_frames(const Options& o, game::Session& session) {
    const bool series = !o.shots.empty();
    const std::vector<int> frames = series ? o.shots : std::vector<int>{o.shot_at};
    const bool ok = session.shoot(frames, [&o, series](int frame, const Image& img) {
        const std::wstring file = series ? shot_file(o.shot, frame) : o.shot;
        if (!save_bmp(img, file)) return report("Could not write " + narrow(file)), false;
        log_line("shot: " + narrow(file) + " bei Bild " + std::to_string(frame));
        return true;
    });
    if (!ok) report("Not all shots were taken, see evermore.log");
    return ok ? 0 : 1;
}

game::SessionOptions session_options(const Options& o, std::vector<std::uint8_t> rom) {
    game::SessionOptions s;
    s.rom = std::move(rom);
    s.rom_file = o.rom;
    s.room = o.room;
    s.start = o.start;
    s.logic_hz = o.logic_hz;
    s.sram = o.sram;
    s.keys = o.keys;
    s.keys_file = o.keys_file;
    s.load = o.load;
    s.goto_frame = o.goto_frame;
    s.speed = o.speed;
    // Standard: Film überspringen; unbeaufsichtigte Läufe spielen wie das Original (Tests, Galerie). Aufnahmen zählen
    // Bilder des Ablaufs und überspringen nie, auch nicht mit -skipintro on (der Launcher gibt es mit).
    const bool capture = o.shot_at >= 0 || !o.shots.empty();
    s.skip_intro = !capture && o.skip_intro.value_or(!background_mode());
    s.exe_dir = exe_dir();
    return s;
}

// Fenster auf, spielen (ohne ROM nur das leere Fenster) und den Anzeigemodus merken.
int play(const Options& o, game::Session* session) {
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

int run(const Options& o) {
    if (o.version) {
        log_line("re-evermore " EVERMORE_VERSION);
        return 0;
    }
    if (o.help) return report(usage_text()), 0;
    if (o.rom.empty()) return play(o, nullptr);
    // Aus der eigenen Extraktion: ROM einmal lesen und in eigene Daten umsetzen, danach arbeitet die Engine nur
    // noch mit diesen Daten. Eine Datendatei auf der Platte folgt mit M1b.
    std::vector<std::uint8_t> rom;
    const RomCheck c = load_rom(o.rom, rom);
    log_line("ROM " + narrow(o.rom) + ": " + describe(c));
    if (c.status == RomStatus::Missing) return report(describe(c)), 3;
    if (c.status != RomStatus::Supported) return report(describe(c)), 2;
    if (o.check_only) return 0;
    const bool frame_shots = o.shot_at >= 0 || !o.shots.empty();
    if (!o.shot.empty() && !frame_shots) return shoot_room(o, rom);
    std::string err;
    const auto session = game::Session::create(session_options(o, std::move(rom)), err);
    if (!session) return report(err), 1;
    return frame_shots ? shoot_frames(o, *session) : play(o, session.get());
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

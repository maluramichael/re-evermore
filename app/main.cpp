// evermore.exe: Engine für Secret of Evermore (Stand: Szenenablauf vom Logo bis zur ersten Karte, engine/game).
// Alle Schalter: usage_text in options.cpp (evermore.exe -help).
// Exitcodes: 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt, 3 ROM fehlt oder nicht lesbar.
// Protokoll: evermore.log neben der Exe. Der Anzeigemodus beim Beenden (Alt+Enter) steht in evermore.ini daneben
// und gilt beim nächsten Start, wenn -mode fehlt.

#include <algorithm>
#include <chrono>
#include <cwctype>
#include <exception>
#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
#include "core/format.h"

#include "autopilot/autopilot.h"
#include "autopilot/record.h"
#include "autopilot/showcase.h"
#include "core/background.h"
#include "core/log_line.h"
#include "game/session.h"
#include "gfx/room_ppu.h"
#include "options.h"
#include "platform/settings_file.h"
#include "platform/win32_util.h"
#include "platform/window.h"
#include "re/file.h"
#include "re/mem_limit.h"
#include "re/user_dir.h"
#include "rom/rom_check.h"
#include "text/language.h"
#include "world/room.h"

using namespace evermore;

namespace {

// Fehler sichtbar machen: im Hintergrundmodus und im Schaufenster nur ins Log (keine MessageBox, HANDBUCH.md
// Abschnitte 18 und 31).
void report(const std::string& text, bool quiet = false) {
    log_line(text);
    if (!quiet && !background_mode()) show_message(widen(text));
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

// Everything but the route.
autopilot::Options autopilot_options(const Options& o) {
    autopilot::Options a;
    a.god_mode = o.god_mode;
    a.music = !o.showcase_nomusic;
    a.logic_hz = o.logic_hz;
    a.shift_section = o.shift_section;
    a.shift_first = o.shift_first;
    a.shift_last = o.shift_last;
    a.last_section = o.shift_to;
    a.log = [](const std::string& line) { log_line("Autopilot: " + line); };
    if (!o.shot.empty())
        a.picture = [&o](const std::string& name, const Image& img) {
            const std::wstring file = shot_file(o.shot, widen(name));
            if (!save_bmp(img, file)) log_line("Could not write " + narrow(file));
        };
    return a;
}

autopilot::ShowcaseOptions showcase_options(const Options& o) {
    autopilot::ShowcaseOptions watch;
    watch.window = o.showcase_window;
    watch.speed = o.showcase_speed;
    watch.sound = o.showcase_sound;
    watch.hold = o.showcase_hold;
    watch.visible = !o.hidden;
    watch.quit_after = o.quit_after;
    return watch;
}

void log_autopilot(const autopilot::Result& r) {
    for (const std::string& gap : r.gaps) log_line("Autopilot: ohne Nachbau: " + gap);
    for (const std::string& gap : r.known) log_line("Autopilot: bekannte Lücke: " + gap);
    for (const std::string& gap : r.stale) log_line("Autopilot: Lücke geschlossen, aus der Route streichen: " + gap);
    if (!r.failure.empty()) {
        // Line by line: re::log_line cuts a line at 2047 bytes, the state is longer.
        log_line("Autopilot: " + r.failure);
        std::istringstream state(r.state);
        for (std::string line; std::getline(state, line);) log_line(line);
    }
    log_line(evermore::format("Autopilot: {} nach {} Bildern in {:.1f} s, god mode griff {} Mal ein",
                              r.stopped   ? "abgebrochen"
                              : r.clean() ? "durchgespielt"
                                          : "nicht bestanden",
                              r.frames, r.seconds, r.spared));
}

// -autopilot: ohne Fenster und Tongerät; -showcase: derselbe Lauf im Zuschauerfenster. Bericht ins Protokoll.
// Keiner liest oder schreibt eine ini.
int fly(const Options& o, std::vector<std::uint8_t> rom) {
    re::limit_memory("EVERMORE_TEST_MEM_MB");  // Speichergrenze wie bei Tests (HANDBUCH.md Abschnitte 18 und 31)
    const game::GameData data(std::move(rom), Sram{});
    std::vector<TextLanguage> languages;
    if (!o.lang.empty()) languages = find_text_languages(data.rom(), std::filesystem::path(o.rom).parent_path());
    select_text_language(languages, o.lang);
    autopilot::Options a = autopilot_options(o);
    a.route = o.autopilot.empty() ? autopilot::default_route(program_folder()) : std::filesystem::path(o.autopilot);
    if (a.route.empty()) return report("No route folder next to the program (playthrough)", true), 1;
    const autopilot::ShowcaseOptions watch = showcase_options(o);
    const WideSpec wide{o.wide.value_or(true) ? kWide16By9 : 0,
                        o.hud_edges.value_or(true) ? WideHud::Edges : WideHud::Center, o.ui_scale};
    const autopilot::Result r = !o.showcase_record.empty() ? autopilot::record(data, a, o.showcase_record, wide)
                                : o.showcase               ? autopilot::showcase(data, a, watch)
                                                           : autopilot::play(data, a);
    log_autopilot(r);
    return r.stopped || r.clean() ? 0 : 1;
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
    s.god_mode = o.god_mode;
    s.cheats = o.cheats;
    s.menu_key = o.menu_key;
    s.volumes = o.volumes;
    // -lang, sonst die im Menü gewählte Sprache (evermore.ini [game] language), nur im Fenster.
    s.language = o.lang;
    if (s.language.empty() && !background_mode()) {
        const std::wstring ini =
            widen(re::data_file("re-evermore", narrow(program_folder().wstring()), "evermore.ini"));
        s.language = read_setting(ini, "game", "language");
    }
    // Standard: Film überspringen; unbeaufsichtigte Läufe spielen wie das Original (Tests, Galerie). Aufnahmen zählen
    // Bilder des Ablaufs und überspringen nie, auch nicht mit -skipintro on (der Launcher gibt es mit).
    const bool capture = o.shot_at >= 0 || !o.shots.empty();
    s.skip_intro = !capture && o.skip_intro.value_or(!background_mode());
    // Breitbild: nur im Fenster ohne Aufnahme, nicht im Hintergrundmodus (Tests, Galerie, Orakel-Vergleiche).
    // Aufnahmen und Hintergrundläufe bleiben im Bild des Originals, außer -wide on steht ausdrücklich da.
    s.wide = o.wide.value_or(!capture && !background_mode());
    s.hud_at_edges = o.hud_edges.value_or(true);
    s.ui_scale = o.ui_scale;
    s.integer_scale = o.integer_scale;
    s.black_borders = o.border == BorderMode::Black;
    s.exe_dir = program_folder();
    return s;
}

// The start in named steps, and the line that closes the log: what was reached, also when the program dies or gives up.
std::string& last_step() {
    static std::string step = "start";
    return step;
}

void log_step(const char* name) {
    last_step() = name;
    log_line(std::string("Step: ") + name);
}

void log_end(int exit_code) {
    log_line("End: exit code " + std::to_string(exit_code) + " after step: " + last_step());
}

// Fenster auf, spielen (ohne ROM nur das leere Fenster) und den Anzeigemodus merken.
int play(const Options& o, game::Session* session) {
    const std::wstring ini = widen(re::data_file("re-evermore", narrow(program_folder().wstring()), "evermore.ini"));
    const DisplayMode mode = o.mode.value_or(saved_display_mode(ini).value_or(DisplayMode::Window));
    WindowOptions wo;
    wo.border = o.border;
    wo.integer_scale = o.integer_scale;
    wo.renderer = o.renderer;
    if (mode != DisplayMode::Window) wo.fullscreen = mode;  // Ziel von Alt+Enter
    log_step("window");
    Window window(wo);
    if (session) window.present(session->picture());  // das Fenster schreibt das Gerät ins Protokoll
    window.set_mode(mode);  // nach dem ersten Bild: exklusiv braucht das Gerät; im Hintergrundmodus wirkungslos
    log_step(session ? "game running" : "empty window running");
    const auto start = std::chrono::steady_clock::now();
    if (session) session->run(window, o.quit_after);
    while (!session && window.pump()) {
        if (o.quit_after >= 0 &&
            std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() >= o.quit_after)
            break;
        wait_for_message(16);
    }
    if (!background_mode())
        write_setting(ini, "display", re::settings::kWindowKey, display_mode_setting(window.mode()));
    return 0;
}

// Ohne -rom die ROM, die der Launcher gewählt hat (launcher.ini neben der Exe, [launcher] rom): ein Doppelklick auf
// evermore.exe zeigt sonst nur ein schwarzes Fenster.
std::wstring rom_from_launcher_ini() {
    const std::string app_dir = narrow(program_folder().wstring());
    const std::wstring ini = widen(re::data_file("re-evermore", app_dir, "launcher.ini"));
    return widen(read_setting(ini, "launcher", "rom"));
}

// Ohne -rom und ohne launcher.ini: die erste ROM-Datei (.sfc, .smc) im Ordner der Exe, in Namensreihenfolge. So startet
// ./evermore ohne Argumente (macOS, kein Launcher).
std::wstring rom_next_to_exe() {
    std::vector<std::filesystem::path> found;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(program_folder(), ec), end; !ec && it != end; it.increment(ec)) {
        std::wstring ext = it->path().extension().wstring();
        for (wchar_t& c : ext) c = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(c)));
        if ((ext == L".sfc" || ext == L".smc") && it->is_regular_file(ec)) found.push_back(it->path());
    }
    if (found.empty()) return {};
    std::sort(found.begin(), found.end());
    return found.front().wstring();
}

// A checked ROM: autopilot, map picture, pictures of the running game or the game in the window.
int play_rom(const Options& o, std::vector<std::uint8_t> rom) {
    const bool frame_shots = o.shot_at >= 0 || !o.shots.empty();
    if (o.showcase || !o.autopilot.empty() || !o.showcase_record.empty()) {
        log_step("autopilot");
        return fly(o, std::move(rom));
    }
    if (!o.shot.empty() && !frame_shots) {
        log_step("map picture");
        return shoot_room(o, rom);
    }
    log_step("game data");
    std::string err;
    const auto session = game::Session::create(session_options(o, std::move(rom)), err);
    if (!session) return report(err), 1;
    if (!frame_shots) return play(o, session.get());
    log_step("pictures");
    return shoot_frames(o, *session);
}

int run(const Options& given) {
    Options o = given;
    if (o.rom.empty() && !o.version && !o.help) o.rom = rom_from_launcher_ini();
    if (o.rom.empty() && !o.version && !o.help) o.rom = rom_next_to_exe();
    if (o.version) return 0;  // the first line of the log says it
    if (o.help) return report(usage_text()), 0;
    if (o.rom.empty()) {
        log_step("window without a ROM");
        return play(o, nullptr);
    }
    // Aus der eigenen Extraktion: ROM einmal lesen und in eigene Daten umsetzen, danach arbeitet die Engine nur
    // noch mit diesen Daten. Eine Datendatei auf der Platte folgt mit M1b.
    log_step("ROM check");
    std::vector<std::uint8_t> rom;
    const RomCheck c = load_rom(o.rom, rom);
    log_line("ROM " + narrow(o.rom) + ": " + identify(c));
    if (c.status != RomStatus::Supported) {
        report(rom_refusal(c, narrow(o.rom)), o.showcase);
        return c.status == RomStatus::Missing ? 3 : 2;
    }
    if (o.check_only) return 0;
    return play_rom(o, std::move(rom));
}

}  // namespace

#ifdef _WIN32
int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
#else
int main() {  // die Kommandozeile liest command_line_args
#endif
    const auto args = command_line_args();
    const Options o = args ? parse_options(*args) : Options{};
    if (o.background) set_background_mode(true);
    re::log_open(re::data_dir("re-evermore", narrow(program_folder().wstring())) + "/evermore.log");
    log_line("re-evermore " EVERMORE_VERSION);
    log_line("System: " + system_name());
    log_step("command line");
    int code = 1;
    if (!args) {
        report("Command line could not be read");
    } else if (!o.error.empty()) {
        report("Command line: " + narrow(o.error), o.showcase);
    } else {
        try {
            code = run(o);
        } catch (const std::exception& e) {
            report(std::string("Error: ") + e.what(), o.showcase);
        }
    }
    log_end(code);
    return code;
}

#include "options.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cwchar>
#include <cwctype>

#include "autopilot/showcase.h"
#include "core/background.h"
#include "core/strings.h"
#include "core/utf8.h"
#include "debug/debug_keys.h"
#include "gfx/hud_position.h"
#include "platform/settings_file.h"
#include "re/settings_keys.h"

namespace evermore {

std::optional<DisplayMode> parse_display_mode(const std::wstring& v) {
    if (v == L"window") return DisplayMode::Window;
    if (v == L"borderless") return DisplayMode::Borderless;
    if (v == L"exclusive") return DisplayMode::Exclusive;
    return std::nullopt;
}

const wchar_t* display_mode_name(DisplayMode m) {
    return m == DisplayMode::Window ? L"window" : m == DisplayMode::Borderless ? L"borderless" : L"exclusive";
}

const char* display_mode_setting(DisplayMode m) {
    return re::settings::kWindowValues[static_cast<int>(m)];
}

std::optional<DisplayMode> saved_display_mode(const std::filesystem::path& ini) {
    const re::IniFile settings = load_settings(ini);
    if (const auto word = settings.get("display", re::settings::kWindowKey)) {
        for (const DisplayMode m : {DisplayMode::Window, DisplayMode::Borderless, DisplayMode::Exclusive})
            if (*word == display_mode_setting(m)) return m;
        return std::nullopt;
    }
    return parse_display_mode(widen(settings.get("display", "mode").value_or("")));
}

std::wstring shot_file(const std::wstring& shot, int frame) {
    return shot_file(shot, std::to_wstring(frame));
}

std::wstring shot_file(const std::wstring& shot, const std::wstring& tag) {
    std::wstring stem = shot;
    if (stem.size() >= 4) {
        std::wstring tail = stem.substr(stem.size() - 4);
        for (wchar_t& c : tail) c = static_cast<wchar_t>(std::towlower(static_cast<wint_t>(c)));
        if (tail == L".bmp") stem.resize(stem.size() - 4);
    }
    return stem + L"-" + tag + L".bmp";
}

const char* usage_text() {
    return "evermore.exe [options]\n"
           "-rom <file>  -check  -version  -help  -background  -quit <seconds>\n"
           "-room <0..126>  -shot <file.bmp>  -shot-at <frame>  -shots <frame,frame,...>\n"
           "-start <checkpoint>  -goto <frame>  -load <1..9|file>  -speed 1|2|4|8|16\n"
           "-gamepad on|off  -keys <frame>:<key>[:<frames>],...  or  -keys @<file>\n"
           "-sram <file.srm>  -hz 50|60  -skipintro on|off  -godmode on|off  -cheats on|off  -menukey <key>  "
           "-lang english|german|french|spanish  -wide on|off  -hud "
           "edges|center|0..100 (steps of 10)  -uiscale 1..4\n"
           "-mastervolume <0..100>  -musicvolume <0..100>  -sfxvolume <0..100>\n"
           "-autopilot <route folder>  (headless run from power-on, pictures with -shot <file.bmp>)\n"
           "-autopilot-shift <section>:<first>-<last>[:<last section>]  (rerun from that section with extra idle "
           "frames)\n"
           "-showcase  (the same run in a window)  -showcase-window <x>,<y>,<w>,<h>\n"
           "-showcase-speed 1..128|max  (+ and - in the window)  -showcase-sound  -showcase-hold  (keep the window)\n"
           "-showcase-record <file.mp4>  (the same run as a 1920x1080 video with sound, needs ffmpeg)\n"
           "-showcase-nomusic  (watched or recorded run without music, sound effects stay)\n"
           "-mode window|borderless|exclusive  -borders blur|black  -integer on|off  -zoom auto|1x|2x|3x|4x\n"
           "-renderer auto|d3d9|gdi";
}

namespace {

// Höchste Bildnummer, die -shot-at, -shots und -goto annehmen.
constexpr long kMaxFrameArg = 1000000;

bool parse_frame(const std::wstring& v, int& frame) {
    wchar_t* end = nullptr;
    const long n = std::wcstol(v.c_str(), &end, 10);
    if (v.empty() || !end || *end || n < 0 || n > kMaxFrameArg) return false;
    frame = static_cast<int>(n);
    return true;
}

// "70,2200,100": aufsteigend und ohne Doppelte, damit ein Lauf die Bilder der Reihe nach erreicht.
bool parse_frames(const std::wstring& v, std::vector<int>& frames) {
    frames.clear();
    for (std::size_t start = 0; start <= v.size();) {
        const std::size_t end = std::min(v.find(L',', start), v.size());
        int frame = 0;
        if (!parse_frame(v.substr(start, end - start), frame)) return false;
        frames.push_back(frame);
        start = end + 1;
    }
    std::sort(frames.begin(), frames.end());
    frames.erase(std::unique(frames.begin(), frames.end()), frames.end());
    return true;
}

// Prüfpunktnamen und Tastenlisten sind ASCII (docs/slice.md); andere Zeichen werden zu '?'.
std::string ascii(const std::wstring& w) {
    std::string s;
    for (const wchar_t c : w) s += c < 128 ? static_cast<char>(c) : '?';
    return s;
}

// "on" or "off"; anything else leaves `flag` as it is and is an error.
template <class Flag>
void set_on_off(const std::wstring& a, const std::wstring& v, Flag& flag, Options& o) {
    if (v == L"on" || v == L"off")
        flag = v == L"on";
    else
        o.error = a + L" expects on or off";
}

// Grenzen für -showcase-window: Lage wie Windows sie führt (16 Bit), Größe von winzig bis weit über jeden Schirm.
constexpr long kMinPosition = -32768, kMaxPosition = 32767;
constexpr long kMinWindow = 64, kMaxWindow = 16384;

// "<x>,<y>,<b>,<h>", vier ganze Zahlen in ihren Grenzen.
bool parse_window(const std::wstring& v, Rect& out) {
    std::array<long, 4> n{};
    const wchar_t* at = v.c_str();
    for (std::size_t i = 0; i < n.size(); ++i) {
        wchar_t* end = nullptr;
        n[i] = std::wcstol(at, &end, 10);
        if (end == at || *end != (i + 1 < n.size() ? L',' : L'\0')) return false;
        at = end + 1;
        const long low = i < 2 ? kMinPosition : kMinWindow, high = i < 2 ? kMaxPosition : kMaxWindow;
        if (n[i] < low || n[i] > high) return false;
    }
    out = {static_cast<int>(n[0]), static_cast<int>(n[1]), static_cast<int>(n[2]), static_cast<int>(n[3])};
    return true;
}

// Schaufenster (HANDBUCH.md Abschnitt 31).
bool parse_showcase(const std::wstring& a, const std::wstring& v, Options& o) {
    if (a == L"-showcase-record") {
        o.showcase_record = v;
        o.background = true;
        if (v.empty()) o.error = L"-showcase-record expects a file.mp4";
    } else if (a == L"-showcase-window") {
        Rect r;
        if (parse_window(v, r))
            o.showcase_window = r;
        else
            o.error = L"-showcase-window expects x,y,w,h (x, y -32768..32767, w, h 64..16384)";
    } else if (a == L"-showcase-speed") {
        wchar_t* end = nullptr;
        const bool unlocked = v == L"max";
        const long n = unlocked ? autopilot::kShowcaseUnlocked : std::wcstol(v.c_str(), &end, 10);
        if (!unlocked && (v.empty() || *end || n < 1 || n > autopilot::kMaxShowcaseSpeed))
            o.error = L"-showcase-speed expects 1 to 128 or max";
        else
            o.showcase_speed = static_cast<int>(n);
    } else {
        return false;
    }
    return true;
}

// Liest die Option a mit Wert v (Grundfunktionen: ROM, Prüfen, Karte, Bild, unbeaufsichtigt). false, wenn a keine
// davon ist.
bool parse_base(const std::wstring& a, const std::wstring& v, Options& o) {
    if (a == L"-quit") {
        wchar_t* end = nullptr;
        o.quit_after = std::wcstod(v.c_str(), &end);
        // !(x >= 0) lehnt auch nan ab
        if (!end || *end || !(o.quit_after >= 0)) o.error = L"-quit expects seconds";
        o.background = true;  // unbeaufsichtigt: nie in den Vordergrund (HANDBUCH.md Abschnitt 18)
    } else if (a == L"-rom") {
        o.rom = v;
    } else if (a == L"-room") {
        wchar_t* end = nullptr;
        const long n = std::wcstol(v.c_str(), &end, 10);
        if (!end || *end || n < 0 || n >= kRoomCount) o.error = L"-room expects 0 to 126";
        o.room = static_cast<int>(n);
    } else if (a == L"-shot") {
        o.shot = v;
        o.background = true;  // unbeaufsichtigt (HANDBUCH.md Abschnitt 21)
    } else if (a == L"-shot-at") {
        if (!parse_frame(v, o.shot_at)) o.error = L"-shot-at expects a frame 0 to 1000000";
    } else {
        return false;
    }
    return true;
}

// Display (HANDBUCH.md sections 5 to 7).
bool parse_display(const std::wstring& a, const std::wstring& v, Options& o) {
    if (a == L"-mode") {
        if (const auto m = parse_display_mode(v))
            o.mode = m;
        else
            o.error = L"-mode expects window, borderless or exclusive";
    } else if (a == L"-borders") {
        if (v == L"blur" || v == L"black")
            o.border = v == L"blur" ? BorderMode::Blur : BorderMode::Black;
        else
            o.error = L"-borders expects blur or black";
    } else if (a == L"-integer") {
        set_on_off(a, v, o.integer_scale, o);
    } else if (a == L"-zoom") {
        o.zoom = re::settings::zoom_factor(narrow(v));
        if (o.zoom == re::settings::kZoomDefault && v != L"auto") o.error = L"-zoom expects auto, 1x, 2x, 3x or 4x";
    } else if (a == L"-renderer") {
        if (v == L"auto" || v == L"d3d9" || v == L"gdi")
            o.renderer = v == L"auto" ? "auto" : v == L"d3d9" ? "d3d9" : "gdi";
        else
            o.error = L"-renderer expects auto, d3d9 or gdi";
    } else {
        return false;
    }
    return true;
}

// The switches of the scene flow that take on or off.
bool parse_game_switch(const std::wstring& a, const std::wstring& v, Options& o) {
    if (a == L"-godmode")
        set_on_off(a, v, o.god_mode, o);
    else if (a == L"-cheats")
        set_on_off(a, v, o.cheats, o);
    else if (a == L"-wide")
        set_on_off(a, v, o.wide, o);
    else if (a == L"-skipintro")
        set_on_off(a, v, o.skip_intro, o);
    else if (a == L"-gamepad")
        set_on_off(a, v, o.gamepad, o);
    else
        return false;
    return true;
}

// "@<file>": the path stays wide, the session reads the file later (game/input.h, read_key_list).
void parse_keys(const std::wstring& v, Options& o) {
    const bool from_file = starts_with(v, L"@");
    o.keys = from_file ? std::string() : ascii(v);
    o.keys_file = from_file ? v.substr(1) : std::wstring();
    if (v == L"@") o.error = L"-keys @ expects a file";
}

bool is_language(const std::string& lang) {
    return lang == "english" || lang == "german" || lang == "french" || lang == "spanish";
}

// Scene flow (engine/game).
bool parse_game(const std::wstring& a, const std::wstring& v, Options& o) {
    if (a == L"-start") {
        o.start = ascii(v);
    } else if (a == L"-hz") {
        if (v == L"50" || v == L"60")
            o.logic_hz = v == L"50" ? 50 : 60;
        else
            o.error = L"-hz expects 50 or 60";
    } else if (a == L"-sram") {
        o.sram = v;
    } else if (a == L"-keys") {
        parse_keys(v, o);
    } else if (a == L"-hud") {
        o.hud_inset = parse_hud_position(narrow(v));
        if (!o.hud_inset) o.error = L"-hud expects edges, center or 0 to 100 in steps of 10";
    } else if (a == L"-uiscale") {
        if (v.size() == 1 && v[0] >= L'1' && v[0] <= L'4')
            o.ui_scale = v[0] - L'0';
        else
            o.error = L"-uiscale expects 1 to 4";
    } else if (a == L"-lang") {
        o.lang = ascii(v);
        if (!is_language(o.lang)) o.error = L"-lang expects english, german, french or spanish";
    } else if (a == L"-menukey") {
        o.menu_key = ascii(v);
        if (o.menu_key.empty()) o.error = L"-menukey expects a key name such as F10";
    } else {
        return parse_game_switch(a, v, o);
    }
    return true;
}

bool parse_volume(const std::wstring& a, const std::wstring& v, Options& o) {
    std::optional<int>* volume = nullptr;
    if (a == L"-mastervolume")
        volume = &o.volumes.master;
    else if (a == L"-musicvolume")
        volume = &o.volumes.music;
    else if (a == L"-sfxvolume")
        volume = &o.volumes.sfx;
    else
        return false;
    int percent = 0;
    if (parse_frame(v, percent) && percent <= re::settings::kVolumeMax)
        *volume = percent;
    else
        o.error = a + L" expects 0 to 100";
    return true;
}

// Schneller Einstieg zum Iterieren.
bool parse_iterate(const std::wstring& a, const std::wstring& v, Options& o) {
    if (a == L"-goto") {
        if (!parse_frame(v, o.goto_frame)) o.error = L"-goto expects a frame 0 to 1000000";
    } else if (a == L"-shots") {
        if (!parse_frames(v, o.shots)) o.error = L"-shots expects frames 0 to 1000000, separated by commas";
    } else if (a == L"-autopilot") {
        o.autopilot = v;
        o.background = true;  // unbeaufsichtigt: kein Fenster, kein Ton
        if (v.empty()) o.error = L"-autopilot expects the folder of a route";
    } else if (a == L"-autopilot-shift") {
        const int n =
            std::swscanf(v.c_str(), L"%d:%d-%d:%d", &o.shift_section, &o.shift_first, &o.shift_last, &o.shift_to);
        if (n < 3 || o.shift_section < 1 || o.shift_first < 0 || o.shift_last < o.shift_first)
            o.error = L"-autopilot-shift expects <section>:<first>-<last>[:<last section>]";
    } else if (a == L"-load") {
        o.load = v;
        if (v.empty()) o.error = L"-load expects a slot 1 to 9 or a file";
    } else if (a == L"-speed") {
        const auto s = std::find_if(debug::kSpeeds.begin(), debug::kSpeeds.end(),
                                    [&v](int step) { return v == std::to_wstring(step); });
        if (s != debug::kSpeeds.end())
            o.speed = *s;
        else
            o.error = L"-speed expects 1, 2, 4, 8 or 16";
    } else {
        return false;
    }
    return true;
}

// Der Autopilot spielt ab dem Einschalten ein neues Spiel: kein anderer Einstieg, keine anderen Eingaben.
void check_autopilot(Options& o) {
    if (!o.showcase && (o.showcase_window || o.showcase_speed != 1 || o.showcase_sound || o.showcase_hold))
        o.error = L"-showcase-window, -showcase-speed, -showcase-sound and -showcase-hold need -showcase";
    if (o.showcase_nomusic && !o.showcase && o.showcase_record.empty())
        o.error = L"-showcase-nomusic needs -showcase or -showcase-record";
    if (o.autopilot.empty() && !o.showcase && o.showcase_record.empty()) return;
    if (o.showcase && !o.showcase_record.empty()) o.error = L"use either -showcase or -showcase-record";
    const bool elsewhere = o.room || !o.start.empty() || o.goto_frame >= 0 || !o.load.empty() || !o.sram.empty();
    const bool other_input = !o.keys.empty() || !o.keys_file.empty() || o.shot_at >= 0 || !o.shots.empty();
    if (elsewhere || other_input)
        o.error = L"the autopilot plays from power-on: no -room, -start, -goto, -load, -sram, -keys, -shot-at, -shots";
    if (o.rom.empty()) o.error = L"-autopilot, -showcase and -showcase-record need -rom <file>";
}

void check_needs_rom(Options& o) {
    if (o.shot_at >= 0 && o.shot.empty()) o.error = L"-shot-at needs -shot <file.bmp>";
    if (!o.shots.empty() && o.shot.empty()) o.error = L"-shots needs -shot <file.bmp>";
    if (!o.shots.empty() && o.shot_at >= 0) o.error = L"use either -shot-at or -shots";
    // -shot allein zeichnet die ganze Karte: -goto und -load gingen dabei still verloren.
    const bool whole_map = !o.shot.empty() && o.shot_at < 0 && o.shots.empty();
    if (whole_map && (o.goto_frame >= 0 || !o.load.empty())) o.error = L"-goto and -load need -shot-at or -shots";
    if (!o.rom.empty()) return;
    if (o.check_only) o.error = L"-check needs -rom <file>";
    if (!o.shot.empty()) o.error = L"-shot needs -rom <file>";
    if (!o.start.empty()) o.error = L"-start needs -rom <file>";
    if (!o.sram.empty()) o.error = L"-sram needs -rom <file>";
    if (!o.keys.empty() || !o.keys_file.empty()) o.error = L"-keys needs -rom <file>";
    if (o.goto_frame >= 0) o.error = L"-goto needs -rom <file>";
    if (!o.load.empty()) o.error = L"-load needs -rom <file>";
}

Options parse_args(const std::vector<std::wstring>& args, Options o) {
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        if (a == L"-background") {
            o.background = true;
            o.hidden = true;
        } else if (a == L"-showcase") {
            o.showcase = true;
        } else if (a == L"-showcase-nomusic") {
            o.showcase_nomusic = true;
        } else if (a == L"-showcase-sound") {
            o.showcase_sound = true;
        } else if (a == L"-showcase-hold") {
            o.showcase_hold = true;
        } else if (a == L"-check") {
            o.check_only = true;
        } else if (a == L"-version") {
            o.version = true;
        } else if (a == L"-help") {
            o.help = true;
        } else if (i + 1 < args.size() && (parse_base(a, args[i + 1], o) || parse_display(a, args[i + 1], o) ||
                                           parse_game(a, args[i + 1], o) || parse_iterate(a, args[i + 1], o) ||
                                           parse_showcase(a, args[i + 1], o) || parse_volume(a, args[i + 1], o))) {
            ++i;
        } else {
            o.error = L"unknown option: " + a;
        }
    }
    check_needs_rom(o);
    check_autopilot(o);
    return o;
}

int window_dimension(const std::optional<std::string>& text) {
    if (!text) return 0;
    int number = 0;
    const char* end = text->data() + text->size();
    const auto [stop, error] = std::from_chars(text->data(), end, number);
    return error == std::errc{} && stop == end ? number : -1;
}

Options stored_options(const std::filesystem::path& program_dir) {
    const re::IniFile launcher = load_settings(program_dir / L"launcher.ini");
    const auto value = [&launcher](const char* key) { return launcher.get("launcher", key); };
    const auto engine = program_dir / L"evermore.ini";

    Options o;
    o.mode = saved_display_mode(engine);
    const re::IniFile settings = load_settings(engine);
    const re::WindowSize size{window_dimension(settings.get("display", re::settings::kWidthKey)),
                              window_dimension(settings.get("display", re::settings::kHeightKey))};
    if (size.valid()) o.window_size = size;
    o.zoom = re::settings::zoom_factor(value(re::settings::kZoomKey).value_or(""));
    const auto integer = value(re::settings::kIntegerScaleKey).value_or(value("integer").value_or(""));
    o.integer_scale = re::settings::parse_switch(integer).value_or(o.integer_scale);
    const auto border = value(re::settings::kBordersKey);
    if (border == "1" || border == re::settings::kBordersValues[1]) o.border = BorderMode::Black;
    o.skip_intro = re::settings::parse_switch(value(re::settings::kSkipIntroKey).value_or(""));
    o.wide = re::settings::parse_switch(value("widescreen").value_or(""));
    o.gamepad = re::settings::parse_switch(value("gamepad").value_or("")).value_or(o.gamepad);
    if (value("hz") == "1") o.logic_hz = 50;
    if (const auto hud = value("hud")) o.hud_inset = *hud == "1" ? kHudCenter : parse_hud_position(*hud);
    if (const auto scale = value("ui_scale")) {
        parse_game(L"-uiscale", widen(*scale), o);
        o.error.clear();  // A damaged saved value leaves the default in place.
    }
    o.lang = value("language").value_or("");
    if (!is_language(o.lang)) o.lang = read_setting(engine, "game", "language");
    return o;
}

}  // namespace

Options parse_options(const std::vector<std::wstring>& args) {
    return parse_args(args, {});
}

Options start_options(const std::vector<std::wstring>& args, const std::filesystem::path& program_dir) {
    Options cli = parse_options(args);
    if (!cli.error.empty() || cli.background || cli.showcase || cli.check_only || cli.help || cli.version ||
        background_mode())
        return cli;
    return parse_args(args, stored_options(program_dir));
}

}  // namespace evermore

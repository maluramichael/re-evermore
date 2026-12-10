#include "settings.h"

#include <windows.h>

#include <algorithm>
#include <iterator>

#include "debug/debug_keys.h"
#include "platform/win32_util.h"

namespace evermore::launcher {
namespace {

constexpr const wchar_t* kSection = L"launcher";
constexpr const wchar_t* kModeNames[] = {L"window", L"borderless", L"exclusive"};
constexpr const wchar_t* kLanguageNames[] = {L"english", L"german", L"french", L"spanish"};

std::size_t speed_index(int index) {
    return static_cast<std::size_t>(std::clamp(index, 0, static_cast<int>(debug::kSpeeds.size()) - 1));
}

// " -name wert" mit maskiertem Wert (Pfade mit Leerzeichen, Anführungszeichen, Backslash am Ende).
std::wstring text_arg(const wchar_t* name, const std::wstring& value) {
    return std::wstring(L" ") + name + L" " + quote_argument(value);
}

// Der Autopilot spielt ab dem Einschalten (app/options.cpp, check_autopilot): gemerkte Einstiege, Spielstände und
// andere Eingaben gehen dann nicht mit, sonst lehnte die Engine den Start ab.
bool plays_itself(const Settings& st) {
    return st.showcase || !st.autopilot.empty() || !st.showcase_record.empty();
}

// Wo das Spiel beginnt und womit es gespielt wird.
std::wstring entry_args(const Settings& st) {
    std::wstring a;
    if (plays_itself(st)) return a;
    if (!st.sram.empty()) a += text_arg(L"-sram", st.sram);
    if (st.shot_at >= 0) a += L" -shot-at " + std::to_wstring(st.shot_at);
    if (!st.shots.empty()) a += text_arg(L"-shots", st.shots);
    if (st.room != kNoRoom) a += L" -room " + std::to_wstring(st.room);
    if (!st.start.empty()) a += text_arg(L"-start", st.start);
    if (st.goto_frame >= 0) a += L" -goto " + std::to_wstring(st.goto_frame);
    if (!st.keys_file.empty()) a += text_arg(L"-keys", L"@" + st.keys_file);
    if (st.load > 0) a += L" -load " + std::to_wstring(st.load);
    return a;
}

// Schalter des Reiters Developer.
std::wstring developer_args(const Settings& st) {
    std::wstring a = entry_args(st);
    if (st.god_mode) a += L" -godmode on";
    a += L" -speed " + std::to_wstring(debug::kSpeeds[speed_index(st.speed)]);
    return a;
}

// Aufnahmen und unbeaufsichtigte Läufe; die Engine prüft die Werte selbst.
std::wstring capture_args(const Settings& st) {
    std::wstring a;
    if (!st.shot.empty()) a += text_arg(L"-shot", st.shot);
    if (!st.quit.empty()) a += text_arg(L"-quit", st.quit);
    if (st.background) a += L" -background";
    if (!st.autopilot.empty()) a += text_arg(L"-autopilot", st.autopilot);
    if (!st.showcase_record.empty()) return a + text_arg(L"-showcase-record", st.showcase_record);
    if (!st.showcase) return a;
    a += L" -showcase";
    if (!st.showcase_window.empty()) a += text_arg(L"-showcase-window", st.showcase_window);
    if (!st.showcase_speed.empty()) a += text_arg(L"-showcase-speed", st.showcase_speed);
    if (st.showcase_sound) a += L" -showcase-sound";
    if (st.showcase_hold) a += L" -showcase-hold";
    return a;
}

std::wstring ini_text(const std::wstring& ini, const wchar_t* key) {
    wchar_t buf[MAX_PATH] = {};
    GetPrivateProfileStringW(kSection, key, L"", buf, MAX_PATH, ini.c_str());
    return trimmed(buf);
}

}  // namespace

std::wstring engine_args(const std::wstring& rom, const Settings& st) {
    std::wstring a = text_arg(L"-rom", rom) + developer_args(st) + capture_args(st);
    a += st.skip_intro ? L" -skipintro on" : L" -skipintro off";
    a += st.hz == 1 ? L" -hz 50" : L" -hz 60";
    a += std::wstring(L" -lang ") + kLanguageNames[std::clamp(st.language, 0, 3)];
    if (st.mode > 0 && st.mode <= static_cast<int>(std::size(kModeNames)))
        a += std::wstring(L" -mode ") + kModeNames[st.mode - 1];
    a += st.borders == 1 ? L" -borders black" : L" -borders blur";
    a += st.integer ? L" -integer on" : L" -integer off";
    a += text_arg(L"-menukey", st.menu_key.empty() ? L"F10" : st.menu_key);
    a += st.wide ? L" -wide on" : L" -wide off";
    a += st.hud == 1 ? L" -hud center" : L" -hud edges";
    a += L" -uiscale " + std::to_wstring(std::clamp(st.ui_scale, 1, 4));
    a += st.renderer == 1 ? L" -renderer warp" : L" -renderer d3d11";
    return a;
}

Settings read_settings(const std::wstring& ini) {
    Settings st;
    const auto get = [&ini](const wchar_t* key, int fallback) {
        return static_cast<int>(GetPrivateProfileIntW(kSection, key, fallback, ini.c_str()));
    };
    st.skip_intro = get(L"skip_intro", 1) != 0;
    st.hz = get(L"hz", 0) == 1 ? 1 : 0;
    const std::wstring language = ini_text(ini, L"language");
    for (int i = 0; i < static_cast<int>(std::size(kLanguageNames)); ++i)
        if (language == kLanguageNames[i]) st.language = i;
    st.mode = std::clamp(get(L"mode", 0), 0, 3);
    st.borders = get(L"borders", 0) == 1 ? 1 : 0;
    st.integer = get(L"integer", 1) != 0;
    st.menu_key = ini_text(ini, L"menu_key");
    st.wide = get(L"widescreen", 1) != 0;
    st.hud = get(L"hud", 0) == 1 ? 1 : 0;
    st.ui_scale = std::clamp(get(L"ui_scale", 1), 1, 4);
    if (st.menu_key.empty()) st.menu_key = L"F10";
    st.renderer = get(L"renderer", 0) == 1 ? 1 : 0;
    st.room = get(L"room", kNoRoom);
    st.start = ini_text(ini, L"start");
    st.goto_frame = std::max(get(L"goto", -1), -1);
    st.keys_file = ini_text(ini, L"keys_file");
    st.speed = static_cast<int>(speed_index(get(L"speed", 0)));
    st.load = std::clamp(get(L"load", 0), 0, debug::kDevSlots);
    st.sram = ini_text(ini, L"sram");
    return st;
}

void save_settings(const std::wstring& ini, const std::wstring& rom, const Settings& st) {
    const auto put = [&ini](const wchar_t* key, const std::wstring& v) {
        WritePrivateProfileStringW(kSection, key, v.c_str(), ini.c_str());
    };
    put(L"rom", rom);
    put(L"room", std::to_wstring(st.room));
    put(L"skip_intro", st.skip_intro ? L"1" : L"0");
    put(L"hz", std::to_wstring(st.hz));
    put(L"language", kLanguageNames[std::clamp(st.language, 0, 3)]);
    put(L"mode", std::to_wstring(st.mode));
    put(L"borders", std::to_wstring(st.borders));
    put(L"integer", st.integer ? L"1" : L"0");
    put(L"menu_key", st.menu_key);
    put(L"widescreen", st.wide ? L"1" : L"0");
    put(L"hud", std::to_wstring(st.hud));
    put(L"ui_scale", std::to_wstring(st.ui_scale));
    put(L"renderer", std::to_wstring(st.renderer));
    put(L"start", st.start);
    put(L"goto", std::to_wstring(st.goto_frame));
    put(L"keys_file", st.keys_file);
    put(L"speed", std::to_wstring(st.speed));
    put(L"load", std::to_wstring(st.load));
    put(L"sram", st.sram);
}

}  // namespace evermore::launcher

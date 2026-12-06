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

std::size_t speed_index(int index) {
    return static_cast<std::size_t>(std::clamp(index, 0, static_cast<int>(debug::kSpeeds.size()) - 1));
}

// Schalter des Reiters Developer; Texte in Anführungszeichen (Pfade mit Leerzeichen).
std::wstring developer_args(const Settings& st) {
    std::wstring a;
    if (st.room != kNoRoom) a += L" -room " + std::to_wstring(st.room);
    if (!st.start.empty()) a += L" -start \"" + st.start + L"\"";
    if (st.goto_frame >= 0) a += L" -goto " + std::to_wstring(st.goto_frame);
    if (!st.keys_file.empty()) a += L" -keys \"@" + st.keys_file + L"\"";
    if (st.load > 0) a += L" -load " + std::to_wstring(st.load);
    a += L" -speed " + std::to_wstring(debug::kSpeeds[speed_index(st.speed)]);
    return a;
}

// Spielstände und unbeaufsichtigte Läufe; die Engine prüft die Werte selbst.
std::wstring capture_args(const Settings& st) {
    std::wstring a;
    if (!st.sram.empty()) a += L" -sram \"" + st.sram + L"\"";
    if (!st.shot.empty()) a += L" -shot \"" + st.shot + L"\"";
    if (st.shot_at >= 0) a += L" -shot-at " + std::to_wstring(st.shot_at);
    if (!st.shots.empty()) a += L" -shots \"" + st.shots + L"\"";
    if (!st.quit.empty()) a += L" -quit \"" + st.quit + L"\"";
    if (st.background) a += L" -background";
    return a;
}

std::wstring ini_text(const std::wstring& ini, const wchar_t* key) {
    wchar_t buf[MAX_PATH] = {};
    GetPrivateProfileStringW(kSection, key, L"", buf, MAX_PATH, ini.c_str());
    return trimmed(buf);
}

}  // namespace

std::wstring engine_args(const Settings& st) {
    std::wstring a = developer_args(st) + capture_args(st);
    a += st.skip_intro ? L" -skipintro on" : L" -skipintro off";
    a += st.hz == 1 ? L" -hz 50" : L" -hz 60";
    if (st.mode > 0 && st.mode <= static_cast<int>(std::size(kModeNames)))
        a += std::wstring(L" -mode ") + kModeNames[st.mode - 1];
    a += st.borders == 1 ? L" -borders black" : L" -borders blur";
    a += st.integer ? L" -integer on" : L" -integer off";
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
    st.mode = std::clamp(get(L"mode", 0), 0, 3);
    st.borders = get(L"borders", 0) == 1 ? 1 : 0;
    st.integer = get(L"integer", 1) != 0;
    st.renderer = get(L"renderer", 0) == 1 ? 1 : 0;
    st.room = get(L"room", kNoRoom);
    st.start = ini_text(ini, L"start");
    st.goto_frame = std::max(get(L"goto", -1), -1);
    st.keys_file = ini_text(ini, L"keys_file");
    st.speed = static_cast<int>(speed_index(get(L"speed", 0)));
    st.load = std::clamp(get(L"load", 0), 0, debug::kDevSlots);
    st.sram = ini_text(ini, L"sram");
    st.shot = ini_text(ini, L"shot");
    st.shot_at = std::max(get(L"shot_at", -1), -1);
    st.shots = ini_text(ini, L"shots");
    st.quit = ini_text(ini, L"quit");
    st.background = get(L"background", 0) != 0;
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
    put(L"mode", std::to_wstring(st.mode));
    put(L"borders", std::to_wstring(st.borders));
    put(L"integer", st.integer ? L"1" : L"0");
    put(L"renderer", std::to_wstring(st.renderer));
    put(L"start", st.start);
    put(L"goto", std::to_wstring(st.goto_frame));
    put(L"keys_file", st.keys_file);
    put(L"speed", std::to_wstring(st.speed));
    put(L"load", std::to_wstring(st.load));
    put(L"sram", st.sram);
    put(L"shot", st.shot);
    put(L"shot_at", std::to_wstring(st.shot_at));
    put(L"shots", st.shots);
    put(L"quit", st.quit);
    put(L"background", st.background ? L"1" : L"0");
}

}  // namespace evermore::launcher

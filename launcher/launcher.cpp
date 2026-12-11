// re-evermore-launcher.exe: Startfenster für re-evermore (HANDBUCH.md Abschnitt 11, erste Fassung ohne Mods).
//   re-evermore-launcher.exe [-rom <datei>] [-background] [-quit <s>] [-play]
// ROM wählen und prüfen (derselbe Code wie Engine und Setup), "Play" startet evermore.exe aus demselben Ordner
// (installiert: re-evermore.exe) mit dem Spiel ab dem Einschalten. Der Reiter Developer wählt stattdessen eine Karte
// oder einen Prüfpunkt und springt an eine Stelle (settings.h). Gemerkt in launcher.ini neben der Exe; ohne Eintrag
// dort nimmt der Launcher die ROM aus dem Apps-Eintrag des Setups.
// Testschalter: -background (unsichtbar angelegt, nie im Vordergrund, setzt EVERMORE_BACKGROUND), -quit <s>
// (nach s Sekunden schließen), -play (sofort starten und schließen). Exitcodes: 0 ok, 1 Fehler.
#include <windows.h>

#include <commctrl.h>

#include <cwchar>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

#include "core/background.h"
#include "core/win_handle.h"
#include "debug/debug_keys.h"
#include "launcher_resource.h"
#include "platform/win32_util.h"
#include "rom/rom_check.h"
#include "settings.h"
#include "text/language.h"
#include "world/room.h"

#ifndef EVERMORE_VERSION
#define EVERMORE_VERSION "dev"
#endif

using namespace evermore;
using namespace evermore::launcher;

namespace {

const UINT_PTR kQuitTimer = 1;

// Zustand des Dialogs: aus der Kommandozeile, über lParam an den Dialog gereicht und dort unter DWLP_USER abgelegt.
struct LauncherState {
    std::wstring rom_arg;    // -rom
    double quit_after = -1;  // -quit <s>
    bool play_now = false;   // -play
    bool modeless = false;   // im Hintergrundmodus als nicht-modaler Dialog angelegt
    int exit_code = 0;
};

LauncherState& state_of(HWND dlg) {
    return *reinterpret_cast<LauncherState*>(GetWindowLongPtrW(dlg, DWLP_USER));
}

// EndDialog wirkt nur bei modalen Dialogen; der nicht-modale wird zerstört und beendet die Nachrichtenschleife.
void close_dialog(HWND dlg) {
    if (!state_of(dlg).modeless) {
        EndDialog(dlg, 0);
        return;
    }
    DestroyWindow(dlg);
    PostQuitMessage(0);
}

std::wstring ini_path() {
    return exe_dir() + L"\\launcher.ini";
}

// Einstellungen nur außerhalb des Hintergrundmodus lesen und schreiben (HANDBUCH.md Abschnitt 18).
void remember(const std::wstring& rom, const Settings& st) {
    if (!background_mode()) save_settings(ini_path(), rom, st);
}

std::wstring engine_path() {
    for (const wchar_t* name : {L"evermore.exe", L"re-evermore.exe"}) {
        const std::wstring p = exe_dir() + L"\\" + name;
        if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES) return p;
    }
    return L"";
}

// Gewählte Karte oder kNoRoom (Spiel ab dem Einschalten).
int selected_room(HWND dlg) {
    const LRESULT i = SendDlgItemMessageW(dlg, IDC_ROOM, CB_GETCURSEL, 0, 0);
    return i == CB_ERR || i == 0 ? kNoRoom : static_cast<int>(i) - 1;
}

int selected(HWND dlg, int id) {
    const LRESULT i = SendDlgItemMessageW(dlg, id, CB_GETCURSEL, 0, 0);
    return i == CB_ERR ? 0 : static_cast<int>(i);
}

bool checked(HWND dlg, int id) {
    return IsDlgButtonChecked(dlg, id) == BST_CHECKED;
}

// Bildnummer aus dem Feld, -1 wenn leer oder keine Zahl.
int frame_field(HWND dlg, int id) {
    const std::wstring text = trimmed(dialog_text(dlg, id));
    wchar_t* end = nullptr;
    const long n = std::wcstol(text.c_str(), &end, 10);
    return text.empty() || *end || n < 0 || n > 1000000 ? -1 : static_cast<int>(n);
}

// Felder des Reiters Developer.
void read_developer(HWND dlg, Settings& st) {
    st.room = selected_room(dlg);
    st.start = trimmed(dialog_text(dlg, IDC_START));
    st.goto_frame = frame_field(dlg, IDC_GOTO);
    st.keys_file = trimmed(dialog_text(dlg, IDC_KEYFILE));
    st.speed = selected(dlg, IDC_SPEED);
    st.load = selected(dlg, IDC_LOAD);
    st.sram = trimmed(dialog_text(dlg, IDC_SRAM));
    st.shot = trimmed(dialog_text(dlg, IDC_SHOT));
    st.shot_at = frame_field(dlg, IDC_SHOT_AT);
    st.shots = trimmed(dialog_text(dlg, IDC_SHOTS));
    st.quit = trimmed(dialog_text(dlg, IDC_QUIT));
    st.background = checked(dlg, IDC_BACKGROUND);
    st.autopilot = trimmed(dialog_text(dlg, IDC_AUTOPILOT));
    st.god_mode = checked(dlg, IDC_GODMODE);
    st.showcase = checked(dlg, IDC_SHOWCASE);
    st.showcase_window = trimmed(dialog_text(dlg, IDC_SHOWCASE_WINDOW));
    st.showcase_speed = trimmed(dialog_text(dlg, IDC_SHOWCASE_SPEED));
    st.showcase_sound = checked(dlg, IDC_SHOWCASE_SOUND);
    st.showcase_hold = checked(dlg, IDC_SHOWCASE_HOLD);
    st.showcase_record = trimmed(dialog_text(dlg, kRecordControl));
}

Settings read_controls(HWND dlg) {
    Settings st;
    st.skip_intro = checked(dlg, IDC_SKIP);
    st.hz = selected(dlg, IDC_HZ);
    st.language = selected(dlg, kLanguageControl);
    st.mode = selected(dlg, IDC_MODE);
    st.borders = selected(dlg, IDC_BORDERS);
    st.integer = checked(dlg, IDC_INTEGER);
    st.menu_key = trimmed(dialog_text(dlg, kMenuKeyControl));
    st.wide = checked(dlg, kWideControl);
    st.hud = selected(dlg, kHudControl);
    st.ui_scale = selected(dlg, kUiScaleControl) + 1;
    st.renderer = selected(dlg, IDC_RENDERER);
    read_developer(dlg, st);
    return st;
}

// Reiter und ihre Felder: show_page blendet nur die des gewählten Reiters ein.
struct PageItem {
    int id;
    int page;
};
constexpr const wchar_t* kTabNames[] = {L"Game", L"Graphics", L"Controls", L"Developer"};
constexpr PageItem kPages[] = {
    {IDC_SKIP, 0},
    {IDC_L_HZ, 0},
    {IDC_HZ, 0},
    {kLanguageLabel, 0},
    {kLanguageControl, 0},
    {IDC_L_MODE, 1},
    {IDC_MODE, 1},
    {IDC_L_BORDERS, 1},
    {IDC_BORDERS, 1},
    {IDC_INTEGER, 1},
    {IDC_L_RENDERER, 1},
    {IDC_RENDERER, 1},
    {kWideControl, 1},
    {kHudLabel, 1},
    {kHudControl, 1},
    {kUiScaleLabel, 1},
    {kUiScaleControl, 1},
    {IDC_KEYS, 2},
    {kMenuKeyLabel, 2},
    {kMenuKeyControl, 2},
    {IDC_L_ROOM, 3},
    {IDC_ROOM, 3},
    {IDC_L_START, 3},
    {IDC_START, 3},
    {IDC_L_GOTO, 3},
    {IDC_GOTO, 3},
    {IDC_L_KEYFILE, 3},
    {IDC_KEYFILE, 3},
    {IDC_L_SPEED, 3},
    {IDC_SPEED, 3},
    {IDC_L_LOAD, 3},
    {IDC_LOAD, 3},
    {IDC_L_SRAM, 3},
    {IDC_SRAM, 3},
    {IDC_L_QUIT, 3},
    {IDC_QUIT, 3},
    {IDC_L_SHOT, 3},
    {IDC_SHOT, 3},
    {IDC_L_SHOT_AT, 3},
    {IDC_SHOT_AT, 3},
    {IDC_L_SHOTS, 3},
    {IDC_SHOTS, 3},
    {IDC_BACKGROUND, 3},
    {IDC_L_AUTOPILOT, 3},
    {IDC_AUTOPILOT, 3},
    {IDC_GODMODE, 3},
    {IDC_SHOWCASE, 3},
    {IDC_L_SHOWCASE_WINDOW, 3},
    {IDC_SHOWCASE_WINDOW, 3},
    {IDC_L_SHOWCASE_SPEED, 3},
    {IDC_SHOWCASE_SPEED, 3},
    {IDC_SHOWCASE_SOUND, 3},
    {IDC_SHOWCASE_HOLD, 3},
    {kRecordLabel, 3},
    {kRecordControl, 3},
};

void show_page(HWND dlg, int page) {
    for (const PageItem& item : kPages) ShowWindow(GetDlgItem(dlg, item.id), item.page == page ? SW_SHOW : SW_HIDE);
}

// Die Dialogsprachen der ROMs neben der gewählten (text/language.h), als Zeile für den Status.
std::wstring languages_line(const std::wstring& rom) {
    std::vector<std::uint8_t> bytes;
    load_rom(rom, bytes);
    std::wstring line = L"Languages found: English";
    for (const TextLanguage& l : find_text_languages(bytes, std::filesystem::path(rom).parent_path())) {
        const std::string_view name = l.name;
        line += name == "german" ? L", Deutsch" : (name == "french" ? L", Français" : L", Español");
    }
    return line;
}

void refresh(HWND dlg) {
    const std::wstring rom = dialog_text(dlg, IDC_ROM);
    std::wstring text;
    bool ok = false;
    if (rom.empty()) {
        text = L"Choose your Secret of Evermore ROM (Europe release, .sfc or .smc).";
    } else {
        const RomCheck c = check_rom_file(rom);
        ok = c.status == RomStatus::Supported;
        text = widen(describe(c));
        if (ok) text += L"\r\n" + languages_line(rom);
    }
    if (engine_path().empty()) {
        text += L"\r\nevermore.exe is missing next to the launcher.";
        ok = false;
    }
    SetDlgItemTextW(dlg, IDC_STATUS, text.c_str());
    EnableWindow(GetDlgItem(dlg, IDOK), ok);
}

bool play(HWND dlg) {
    const std::wstring rom = dialog_text(dlg, IDC_ROM), exe = engine_path();
    if (exe.empty() || check_rom_file(rom).status != RomStatus::Supported) return false;
    const Settings st = read_controls(dlg);
    remember(rom, st);
    std::wstring line = L"\"" + exe + L"\"" + engine_args(rom, st);
    if (background_mode()) line += L" -quit 1";  // Testlauf: Engine beendet sich selbst
    std::vector<wchar_t> buf(line.begin(), line.end());
    buf.push_back(0);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, 0, nullptr, exe_dir().c_str(), &si, &pi))
        return false;
    const UniqueHandle thread(pi.hThread), process(pi.hProcess);
    return true;
}

void fill_combo(HWND dlg, int id, std::initializer_list<const wchar_t*> items, int current) {
    for (const wchar_t* item : items) SendDlgItemMessageW(dlg, id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item));
    SendDlgItemMessageW(dlg, id, CB_SETCURSEL, current, 0);
}

void set_frame_field(HWND dlg, int id, int frame) {
    SetDlgItemTextW(dlg, id, frame < 0 ? L"" : std::to_wstring(frame).c_str());
}

// Untere Hälfte des Reiters Developer: Spielstände und Aufnahmen.
void fill_capture(HWND dlg, const Settings& s) {
    SetDlgItemTextW(dlg, IDC_SRAM, s.sram.c_str());
    SetDlgItemTextW(dlg, IDC_QUIT, s.quit.c_str());
    SetDlgItemTextW(dlg, IDC_SHOT, s.shot.c_str());
    set_frame_field(dlg, IDC_SHOT_AT, s.shot_at);
    SetDlgItemTextW(dlg, IDC_SHOTS, s.shots.c_str());
    CheckDlgButton(dlg, IDC_BACKGROUND, s.background ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemTextW(dlg, IDC_AUTOPILOT, s.autopilot.c_str());
    CheckDlgButton(dlg, IDC_GODMODE, s.god_mode ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(dlg, IDC_SHOWCASE, s.showcase ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemTextW(dlg, IDC_SHOWCASE_WINDOW, s.showcase_window.c_str());
    SetDlgItemTextW(dlg, IDC_SHOWCASE_SPEED, s.showcase_speed.c_str());
    CheckDlgButton(dlg, IDC_SHOWCASE_SOUND, s.showcase_sound ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(dlg, IDC_SHOWCASE_HOLD, s.showcase_hold ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemTextW(dlg, kRecordControl, s.showcase_record.c_str());
}

// Felder des Reiters Developer.
void fill_developer(HWND dlg, const Settings& s) {
    SendDlgItemMessageW(dlg, IDC_ROOM, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"None: play from the start"));
    for (int i = 0; i < kRoomCount; ++i) {
        const std::wstring item = L"Map " + std::to_wstring(i) + (i == kCathedralRoom ? L" (cathedral)" : L"");
        SendDlgItemMessageW(dlg, IDC_ROOM, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
    }
    SendDlgItemMessageW(dlg, IDC_ROOM, CB_SETCURSEL, (s.room >= 0 && s.room < kRoomCount) ? s.room + 1 : 0, 0);
    SetDlgItemTextW(dlg, IDC_START, s.start.c_str());
    set_frame_field(dlg, IDC_GOTO, s.goto_frame);
    SetDlgItemTextW(dlg, IDC_KEYFILE, s.keys_file.c_str());
    for (const int speed : debug::kSpeeds) {
        const std::wstring item = std::to_wstring(speed) + L"x";
        SendDlgItemMessageW(dlg, IDC_SPEED, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
    }
    SendDlgItemMessageW(dlg, IDC_SPEED, CB_SETCURSEL, s.speed, 0);
    SendDlgItemMessageW(dlg, IDC_LOAD, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"None"));
    for (int slot = 1; slot <= debug::kDevSlots; ++slot) {
        const std::wstring item = L"Slot " + std::to_wstring(slot);
        SendDlgItemMessageW(dlg, IDC_LOAD, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
    }
    SendDlgItemMessageW(dlg, IDC_LOAD, CB_SETCURSEL, s.load, 0);
}

// ROM und Einstellungen: Kommandozeile vor launcher.ini vor dem Apps-Eintrag des Setups; im Hintergrundmodus ohne ini.
void fill_controls(HWND dlg, const LauncherState& st) {
    std::wstring rom = st.rom_arg;
    if (!background_mode() && rom.empty()) {
        wchar_t buf[MAX_PATH] = {};
        GetPrivateProfileStringW(L"launcher", L"rom", L"", buf, MAX_PATH, ini_path().c_str());
        rom = buf;
    }
    if (rom.empty()) rom = read_user_registry(kUninstallKey, L"RomPath");
    const Settings s = background_mode() ? Settings{} : read_settings(ini_path());
    SetDlgItemTextW(dlg, IDC_ROM, rom.c_str());
    CheckDlgButton(dlg, IDC_SKIP, s.skip_intro ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(dlg, IDC_INTEGER, s.integer ? BST_CHECKED : BST_UNCHECKED);
    SetDlgItemTextW(dlg, kMenuKeyControl, s.menu_key.c_str());
    CheckDlgButton(dlg, kWideControl, s.wide ? BST_CHECKED : BST_UNCHECKED);
    fill_combo(dlg, kHudControl, {L"At the window edges", L"In the middle"}, s.hud);
    fill_combo(dlg, kUiScaleControl, {L"1x", L"2x", L"3x", L"4x"}, s.ui_scale - 1);
    fill_combo(dlg, IDC_HZ, {L"60 Hz", L"50 Hz (like the European original)"}, s.hz);
    fill_combo(dlg, kLanguageControl, {L"English", L"Deutsch", L"Français", L"Español"}, s.language);
    fill_combo(dlg, IDC_MODE, {L"As last used", L"Window", L"Borderless fullscreen", L"Exclusive fullscreen"}, s.mode);
    fill_combo(dlg, IDC_BORDERS, {L"Blurred picture", L"Black"}, s.borders);
    fill_combo(dlg, IDC_RENDERER, {L"Automatic (Direct3D 9)", L"Software (GDI)"}, s.renderer);
    SetDlgItemTextW(
        dlg, IDC_KEYS,
        L"Arrow keys: D-pad\r\nW: X   A: Y   S: B   D: A\r\nQ: L   E: R\r\nEnter: Start   Backspace: Select\r\n"
        L"Esc: skip a running film, otherwise the save menu (nine slots)\r\n"
        L"F5 save, F9 load, F10 internal menu, Tab fast forward, F1 overlay\r\n"
        L"Changeable in evermore.ini under [keys].");
    fill_developer(dlg, s);
    fill_capture(dlg, s);
    HWND tabs = GetDlgItem(dlg, IDC_TABS);
    for (int i = 0; i < static_cast<int>(std::size(kTabNames)); ++i) {
        TCITEMW item = {};
        item.mask = TCIF_TEXT;
        item.pszText = const_cast<LPWSTR>(kTabNames[i]);
        TabCtrl_InsertItem(tabs, i, &item);
    }
    show_page(dlg, 0);
}

INT_PTR init_dialog(HWND dlg, LauncherState& st) {
    SetWindowLongPtrW(dlg, DWLP_USER, reinterpret_cast<LONG_PTR>(&st));
    SetWindowTextW(dlg, (L"re-evermore " + widen(EVERMORE_VERSION)).c_str());
    HICON icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    SendMessageW(dlg, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
    SendMessageW(dlg, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
    fill_controls(dlg, st);
    refresh(dlg);
    if (st.quit_after >= 0) SetTimer(dlg, kQuitTimer, static_cast<UINT>(st.quit_after * 1000), nullptr);
    if (st.play_now) {
        if (!play(dlg)) st.exit_code = 1;
        close_dialog(dlg);
    }
    // FALSE: kein Fokus setzen; im Hintergrundmodus wird der Dialog nach dem Anlegen ohne Aktivierung gezeigt.
    return background_mode() ? FALSE : TRUE;
}

INT_PTR CALLBACK dialog_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {  // NOLINT(bugprone-switch-missing-default-case): Rest: FALSE
        case WM_INITDIALOG:
            return init_dialog(dlg, *reinterpret_cast<LauncherState*>(lp));
        case WM_TIMER:
            if (wp == kQuitTimer) close_dialog(dlg);
            return TRUE;
        case WM_NOTIFY:
            if (reinterpret_cast<NMHDR*>(lp)->idFrom == IDC_TABS && reinterpret_cast<NMHDR*>(lp)->code == TCN_SELCHANGE)
                show_page(dlg, TabCtrl_GetCurSel(GetDlgItem(dlg, IDC_TABS)));
            return TRUE;
        case WM_COMMAND:
            switch (LOWORD(wp)) {  // NOLINT(bugprone-switch-missing-default-case): Rest: FALSE
                case IDC_ROM:
                    if (HIWORD(wp) == EN_CHANGE) refresh(dlg);
                    return TRUE;
                case IDC_BROWSE:
                    browse_rom(dlg, IDC_ROM);
                    return TRUE;
                case IDOK:
                    if (play(dlg)) close_dialog(dlg);
                    return TRUE;
                case IDCANCEL:
                    remember(dialog_text(dlg, IDC_ROM), read_controls(dlg));
                    close_dialog(dlg);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

LauncherState parse_args(const std::vector<std::wstring>& args) {
    LauncherState st;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        const bool has_value = i + 1 < args.size();
        if (a == L"-rom" && has_value) {
            st.rom_arg = trimmed(args[++i]);
        } else if (a == L"-background") {
            set_background_mode(true);
        } else if (a == L"-play") {
            st.play_now = true;
        } else if (a == L"-quit" && has_value) {
            st.quit_after = std::wcstod(args[++i].c_str(), nullptr);
            set_background_mode(true);
        }
    }
    return st;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    const auto args = command_line_args();
    if (!args) return 1;
    LauncherState st = parse_args(*args);
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_STANDARD_CLASSES | ICC_TAB_CLASSES};
    InitCommonControlsEx(&icc);
    const LPARAM param = reinterpret_cast<LPARAM>(&st);
    if (background_mode()) {
        st.modeless = true;
        // Unsichtbar anlegen, dann hinten ohne Aktivierung zeigen (HANDBUCH.md Abschnitt 18).
        HWND dlg = CreateDialogParamW(inst, MAKEINTRESOURCEW(IDD_LAUNCHER), nullptr, dialog_proc, param);
        if (!dlg) return st.play_now ? st.exit_code : 1;
        SetWindowPos(dlg, HWND_BOTTOM, kBackgroundPos, kBackgroundPos, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        MSG m;
        while (GetMessageW(&m, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(dlg, &m)) {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
        }
        return st.exit_code;
    }
    DialogBoxParamW(inst, MAKEINTRESOURCEW(IDD_LAUNCHER), nullptr, dialog_proc, param);
    return st.exit_code;
}

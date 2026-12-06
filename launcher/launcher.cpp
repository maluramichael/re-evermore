// re-evermore-launcher.exe: Startfenster für re-evermore (HANDBUCH.md Abschnitt 11, erste Fassung ohne Mods).
//   re-evermore-launcher.exe [-rom <datei>] [-background] [-quit <s>] [-play]
// ROM wählen und prüfen (derselbe Code wie Engine und Setup), "Play" startet evermore.exe aus demselben Ordner
// (installiert: re-evermore.exe) mit dem Spiel ab dem Einschalten. Als Entwickler-Option lässt sich stattdessen eine
// Karte wählen (0 bis 126, evermore.exe -room). Gemerkt in launcher.ini neben der Exe; ohne Eintrag dort
// nimmt der Launcher die ROM aus dem Apps-Eintrag des Setups.
// Testschalter: -background (unsichtbar angelegt, nie im Vordergrund, setzt EVERMORE_BACKGROUND), -quit <s>
// (nach s Sekunden schließen), -play (sofort starten und schließen). Exitcodes: 0 ok, 1 Fehler.
#include <windows.h>

#include <commctrl.h>

#include <cwchar>
#include <string>
#include <vector>

#include "core/background.h"
#include "core/win_handle.h"
#include "launcher_resource.h"
#include "platform/win32_util.h"
#include "rom/rom_check.h"
#include "world/room.h"

#ifndef EVERMORE_VERSION
#define EVERMORE_VERSION "dev"
#endif

using namespace evermore;

namespace {

const UINT_PTR kQuitTimer = 1;
// Kartenwahl: Eintrag 0 heißt "ab dem Einschalten" (kein -room), Eintrag k + 1 ist Karte k.
constexpr int kNoRoom = -1;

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

// Einstellungen nur außerhalb des Hintergrundmodus schreiben (HANDBUCH.md Abschnitt 18).
void save_settings(const std::wstring& rom, int room, bool skip_intro) {
    if (background_mode()) return;
    WritePrivateProfileStringW(L"launcher", L"skip_intro", skip_intro ? L"1" : L"0", ini_path().c_str());
    WritePrivateProfileStringW(L"launcher", L"rom", rom.c_str(), ini_path().c_str());
    WritePrivateProfileStringW(L"launcher", L"room", std::to_wstring(room).c_str(), ini_path().c_str());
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
    const int room = selected_room(dlg);
    const bool skip_intro = IsDlgButtonChecked(dlg, IDC_SKIP) == BST_CHECKED;
    save_settings(rom, room, skip_intro);
    std::wstring line = L"\"" + exe + L"\" -rom \"" + rom + L"\"";
    if (room != kNoRoom) line += L" -room " + std::to_wstring(room);
    line += skip_intro ? L" -skipintro on" : L" -skipintro off";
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

// ROM und Karte: Kommandozeile vor launcher.ini vor dem Apps-Eintrag des Setups; im Hintergrundmodus ohne ini.
void fill_controls(HWND dlg, const LauncherState& st) {
    std::wstring rom = st.rom_arg;
    int room = kNoRoom;
    bool skip_intro = true;  // Standard: an
    if (!background_mode()) {
        skip_intro = GetPrivateProfileIntW(L"launcher", L"skip_intro", 1, ini_path().c_str()) != 0;
        wchar_t buf[MAX_PATH] = {};
        GetPrivateProfileStringW(L"launcher", L"rom", L"", buf, MAX_PATH, ini_path().c_str());
        if (rom.empty()) rom = buf;
        room = static_cast<int>(GetPrivateProfileIntW(L"launcher", L"room", kNoRoom, ini_path().c_str()));
    }
    if (rom.empty()) rom = read_user_registry(kUninstallKey, L"RomPath");
    SetDlgItemTextW(dlg, IDC_ROM, rom.c_str());
    CheckDlgButton(dlg, IDC_SKIP, skip_intro ? BST_CHECKED : BST_UNCHECKED);
    SendDlgItemMessageW(dlg, IDC_ROOM, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"None: play from the start"));
    for (int i = 0; i < kRoomCount; ++i) {
        const std::wstring item = L"Map " + std::to_wstring(i) + (i == kCathedralRoom ? L" (cathedral)" : L"");
        SendDlgItemMessageW(dlg, IDC_ROOM, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
    }
    SendDlgItemMessageW(dlg, IDC_ROOM, CB_SETCURSEL, (room >= 0 && room < kRoomCount) ? room + 1 : 0, 0);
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
    switch (msg) {
        case WM_INITDIALOG:
            return init_dialog(dlg, *reinterpret_cast<LauncherState*>(lp));
        case WM_TIMER:
            if (wp == kQuitTimer) close_dialog(dlg);
            return TRUE;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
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
                    save_settings(dialog_text(dlg, IDC_ROM), selected_room(dlg),
                                  IsDlgButtonChecked(dlg, IDC_SKIP) == BST_CHECKED);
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
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    const LPARAM param = reinterpret_cast<LPARAM>(&st);
    if (background_mode()) {
        st.modeless = true;
        // Unsichtbar anlegen, dann hinten ohne Aktivierung zeigen (HANDBUCH.md Abschnitt 18).
        HWND dlg = CreateDialogParamW(inst, MAKEINTRESOURCEW(IDD_LAUNCHER), nullptr, dialog_proc, param);
        if (!dlg) return st.play_now ? st.exit_code : 1;
        SetWindowPos(dlg, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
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

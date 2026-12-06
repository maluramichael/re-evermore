// re-evermore-launcher.exe: Startfenster für re-evermore (HANDBUCH.md Abschnitt 11, erste Fassung ohne Mods).
//   re-evermore-launcher.exe [-rom <datei>] [-background] [-quit <s>] [-play]
// ROM wählen und prüfen (derselbe Code wie Engine und Setup), Karte wählen (0 bis 126), "Play" startet evermore.exe
// aus demselben Ordner (installiert: re-evermore.exe). Gemerkt in launcher.ini neben der Exe; ohne Eintrag dort
// nimmt der Launcher die ROM aus dem Apps-Eintrag des Setups.
// Testschalter: -background (unsichtbar angelegt, nie im Vordergrund, setzt EVERMORE_BACKGROUND), -quit <s>
// (nach s Sekunden schließen), -play (sofort starten und schließen). Exitcodes: 0 ok, 1 Fehler.
#include <windows.h>

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>

#include <cwchar>
#include <string>
#include <vector>

#include "core/background.h"
#include "launcher_resource.h"
#include "rom/rom_check.h"

#ifndef EVERMORE_VERSION
#define EVERMORE_VERSION "dev"
#endif

using namespace evermore;

namespace {

const wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\re-evermore";
const UINT_PTR kQuitTimer = 1;

std::wstring g_rom_arg;
double g_quit_after = -1;
bool g_play_now = false;
int g_exit = 0;
bool g_modeless = false;  // im Hintergrundmodus als nicht-modaler Dialog angelegt

// EndDialog wirkt nur bei modalen Dialogen; der nicht-modale wird zerstört und beendet die Nachrichtenschleife.
void close_dialog(HWND dlg) {
    if (!g_modeless) {
        EndDialog(dlg, 0);
        return;
    }
    DestroyWindow(dlg);
    PostQuitMessage(0);
}

std::wstring exe_dir() {
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf, n);
    const size_t cut = p.find_last_of(L"\\/");
    return cut == std::wstring::npos ? L"." : p.substr(0, cut);
}

std::wstring ini_path() {
    return exe_dir() + L"\\launcher.ini";
}

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::wstring trimmed(std::wstring s) {
    while (!s.empty() && (s.back() == L' ' || s.back() == L'"')) s.pop_back();
    while (!s.empty() && (s.front() == L' ' || s.front() == L'"')) s.erase(0, 1);
    return s;
}

std::wstring setup_rom() {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return L"";
    wchar_t buf[MAX_PATH] = {};
    DWORD size = sizeof(buf) - sizeof(wchar_t), type = 0;
    const LONG r = RegQueryValueExW(key, L"RomPath", nullptr, &type, reinterpret_cast<BYTE*>(buf), &size);
    RegCloseKey(key);
    return r == ERROR_SUCCESS && type == REG_SZ ? buf : L"";
}

// Einstellungen nur außerhalb des Hintergrundmodus schreiben (HANDBUCH.md Abschnitt 18).
void save_settings(const std::wstring& rom, int room) {
    if (background_mode()) return;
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

std::wstring dialog_text(HWND dlg, int id) {
    wchar_t buf[MAX_PATH] = {};
    GetDlgItemTextW(dlg, id, buf, MAX_PATH);
    return trimmed(buf);
}

int selected_room(HWND dlg) {
    const LRESULT i = SendDlgItemMessageW(dlg, IDC_ROOM, CB_GETCURSEL, 0, 0);
    return i == CB_ERR ? 16 : static_cast<int>(i);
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

void browse(HWND dlg) {
    wchar_t path[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = dlg;
    ofn.lpstrFilter = L"SNES ROM (*.sfc;*.smc)\0*.sfc;*.smc\0All files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = L"Choose your Secret of Evermore ROM";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&ofn)) SetDlgItemTextW(dlg, IDC_ROM, path);
}

bool play(HWND dlg) {
    const std::wstring rom = dialog_text(dlg, IDC_ROM), exe = engine_path();
    if (exe.empty() || check_rom_file(rom).status != RomStatus::Supported) return false;
    const int room = selected_room(dlg);
    save_settings(rom, room);
    std::wstring line = L"\"" + exe + L"\" -rom \"" + rom + L"\" -room " + std::to_wstring(room);
    if (background_mode()) line += L" -quit 1";  // Testlauf: Engine beendet sich selbst
    std::vector<wchar_t> buf(line.begin(), line.end());
    buf.push_back(0);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, 0, nullptr, exe_dir().c_str(), &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

INT_PTR CALLBACK dialog_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM) {
    switch (msg) {
        case WM_INITDIALOG: {
            SetWindowTextW(dlg, (L"re-evermore " + widen(EVERMORE_VERSION)).c_str());
            HICON icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
            SendMessageW(dlg, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
            SendMessageW(dlg, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
            wchar_t buf[MAX_PATH] = {};
            std::wstring rom = g_rom_arg;
            int room = 16;
            if (!background_mode()) {
                GetPrivateProfileStringW(L"launcher", L"rom", L"", buf, MAX_PATH, ini_path().c_str());
                if (rom.empty()) rom = buf;
                room = static_cast<int>(GetPrivateProfileIntW(L"launcher", L"room", 16, ini_path().c_str()));
            }
            if (rom.empty()) rom = setup_rom();
            SetDlgItemTextW(dlg, IDC_ROM, rom.c_str());
            for (int i = 0; i < 127; ++i) {
                const std::wstring item = L"Map " + std::to_wstring(i) + (i == 16 ? L" (cathedral)" : L"");
                SendDlgItemMessageW(dlg, IDC_ROOM, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
            }
            SendDlgItemMessageW(dlg, IDC_ROOM, CB_SETCURSEL, (room >= 0 && room < 127) ? room : 16, 0);
            refresh(dlg);
            if (g_quit_after >= 0) SetTimer(dlg, kQuitTimer, static_cast<UINT>(g_quit_after * 1000), nullptr);
            if (g_play_now) {
                if (!play(dlg)) g_exit = 1;
                close_dialog(dlg);
            }
            // FALSE: kein Fokus setzen; im Hintergrundmodus wird der Dialog nach dem Anlegen ohne Aktivierung gezeigt.
            return background_mode() ? FALSE : TRUE;
        }
        case WM_TIMER:
            if (wp == kQuitTimer) close_dialog(dlg);
            return TRUE;
        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case IDC_ROM:
                    if (HIWORD(wp) == EN_CHANGE) refresh(dlg);
                    return TRUE;
                case IDC_BROWSE:
                    browse(dlg);
                    return TRUE;
                case IDOK:
                    if (play(dlg)) close_dialog(dlg);
                    return TRUE;
                case IDCANCEL:
                    save_settings(dialog_text(dlg, IDC_ROM), selected_room(dlg));
                    close_dialog(dlg);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return 1;
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        if (a == L"-rom" && i + 1 < argc)
            g_rom_arg = trimmed(argv[++i]);
        else if (a == L"-background")
            set_background_mode(true);
        else if (a == L"-play")
            g_play_now = true;
        else if (a == L"-quit" && i + 1 < argc) {
            g_quit_after = std::wcstod(argv[++i], nullptr);
            set_background_mode(true);
        }
    }
    LocalFree(argv);
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    if (background_mode()) {
        g_modeless = true;
        // Unsichtbar anlegen, dann hinten ohne Aktivierung zeigen (HANDBUCH.md Abschnitt 18).
        HWND dlg = CreateDialogParamW(inst, MAKEINTRESOURCEW(IDD_LAUNCHER), nullptr, dialog_proc, 0);
        if (!dlg) return g_play_now ? g_exit : 1;
        SetWindowPos(dlg, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        MSG m;
        while (GetMessageW(&m, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(dlg, &m)) {
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
        }
        return g_exit;
    }
    DialogBoxParamW(inst, MAKEINTRESOURCEW(IDD_LAUNCHER), nullptr, dialog_proc, 0);
    return g_exit;
}

// re-evermore-setup.exe: installiert re-evermore für Tester ohne Build-Umgebung (HANDBUCH.md Abschnitte 12 und 23).
//   re-evermore-setup.exe                                   Fenster: ROM wählen, Installieren, Deinstallieren
//   re-evermore-setup.exe /S /rom <datei> [/desktop] [/force]   still installieren (/force: auch ohne passende ROM)
//   re-evermore-setup.exe /S /uninstall                     still deinstallieren
// Exitcodes still: 0 ok, 1 Fehler, 2 ROM unbekannt oder nicht unterstützt (ohne /force), 3 ROM fehlt (ohne /force).
// Statt eines Spielordners fragt das Setup nach der eigenen ROM (Secret of Evermore (Europe)); die Prüfung ist
// derselbe Code wie in der Engine (engine/rom/rom_check). Die ROM wird nicht kopiert, nur ihr Pfad gemerkt.
// Installiert wird nur für den angemeldeten Benutzer nach %LOCALAPPDATA%\Programs\re-evermore, ohne Adminrechte.
// Protokoll: %TEMP%\re-evermore-setup.log.
#include <windows.h>

#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstdio>
#include <string>
#include <vector>

#include "resource.h"
#include "rom/rom_check.h"

#ifndef EVERMORE_VERSION
#define EVERMORE_VERSION "dev"
#endif

using namespace evermore;

namespace {

const wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\re-evermore";
const wchar_t kExeName[] = L"re-evermore.exe";
const wchar_t kSetupName[] = L"re-evermore-setup.exe";
const wchar_t kLinkName[] = L"re-evermore.lnk";  // zeigt auf den Launcher
const wchar_t kLauncherName[] = L"re-evermore-launcher.exe";

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

void note(const std::wstring& line) {
    wchar_t tmp[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, tmp)) return;
    FILE* f = nullptr;
    if (_wfopen_s(&f, (std::wstring(tmp) + L"re-evermore-setup.log").c_str(), L"a, ccs=UTF-8") || !f) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fwprintf(f, L"%04u-%02u-%02u %02u:%02u:%02u %ls\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
             line.c_str());
    fclose(f);
}

std::wstring folder(const KNOWNFOLDERID& id) {
    PWSTR p = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p))) out = p;
    CoTaskMemFree(p);
    return out;
}

std::wstring install_dir() {
    return folder(FOLDERID_LocalAppData) + L"\\Programs\\re-evermore";
}
std::wstring start_menu_dir() {
    return folder(FOLDERID_Programs) + L"\\re-evermore";
}
std::wstring desktop_link() {
    return folder(FOLDERID_Desktop) + L"\\" + kLinkName;
}

std::wstring self_path() {
    wchar_t buf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return buf;
}

bool exists(const std::wstring& p) {
    return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring trimmed(std::wstring s) {
    while (!s.empty() && (s.back() == L' ' || s.back() == L'"')) s.pop_back();
    while (!s.empty() && (s.front() == L' ' || s.front() == L'"')) s.erase(0, 1);
    return s;
}

std::wstring reg_get(const wchar_t* name) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return L"";
    wchar_t buf[MAX_PATH] = {};
    DWORD size = sizeof(buf) - sizeof(wchar_t), type = 0;
    const LONG r = RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<BYTE*>(buf), &size);
    RegCloseKey(key);
    return r == ERROR_SUCCESS && type == REG_SZ ? buf : L"";
}

bool reg_set(HKEY key, const wchar_t* name, const std::wstring& value) {
    return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                          static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
}

bool reg_set(HKEY key, const wchar_t* name, DWORD value) {
    return RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value)) ==
           ERROR_SUCCESS;
}

bool write_payload(int id, const std::wstring& path) {
    HRSRC res = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));  // RT_RCDATA
    HGLOBAL h = res ? LoadResource(nullptr, res) : nullptr;
    const void* data = h ? LockResource(h) : nullptr;
    const DWORD size = res ? SizeofResource(nullptr, res) : 0;
    if (!data || !size) return false;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(f, data, size, &written, nullptr) && written == size;
    CloseHandle(f);
    return ok;
}

bool make_link(const std::wstring& lnk, const std::wstring& target, const std::wstring& args,
               const std::wstring& workdir) {
    IShellLinkW* sl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW,
                                reinterpret_cast<void**>(&sl))))
        return false;
    sl->SetPath(target.c_str());
    sl->SetArguments(args.c_str());
    sl->SetWorkingDirectory(workdir.c_str());
    sl->SetIconLocation(target.c_str(), 0);  // eigenes Icon der Engine (HANDBUCH.md Abschnitt 14)
    sl->SetDescription(L"Secret of Evermore with the re-evermore engine");
    IPersistFile* pf = nullptr;
    const bool ok = SUCCEEDED(sl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pf))) &&
                    SUCCEEDED(pf->Save(lnk.c_str(), TRUE));
    if (pf) pf->Release();
    sl->Release();
    return ok;
}

// Installiert re-evermore, merkt sich die ROM (darf leer sein, dann fragt später die Engine). Fehlertext in err.
bool install(const std::wstring& rom, bool desktop, std::wstring& err) {
    const std::wstring dir = install_dir();
    note(L"Installieren nach " + dir + L", ROM " + rom);
    if (SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr) != ERROR_SUCCESS && !exists(dir)) {
        err = L"Could not create " + dir + L".";
        return false;
    }
    const std::wstring exe = dir + L"\\" + kExeName;
    if (!write_payload(IDR_PAYLOAD, exe)) {
        err = L"Could not write " + exe + L". Is re-evermore still running? Close it and try again.";
        return false;
    }
    const std::wstring launcher = dir + L"\\" + kLauncherName;
    if (!write_payload(IDR_LAUNCHER, launcher)) {
        err = L"Could not write " + launcher + L". Is the launcher still running? Close it and try again.";
        return false;
    }
    // Kopie des Setups zum Deinstallieren (Apps-Eintrag). Läuft das Setup schon von dort, bleibt es.
    const std::wstring setup = dir + L"\\" + kSetupName;
    if (lstrcmpiW(self_path().c_str(), setup.c_str()) != 0 && !CopyFileW(self_path().c_str(), setup.c_str(), FALSE)) {
        err = L"Could not write " + setup + L".";
        return false;
    }
    const std::wstring menu = start_menu_dir();
    SHCreateDirectoryExW(nullptr, menu.c_str(), nullptr);
    // Startmenü und Desktop zeigen auf den Launcher; er liest die ROM aus dem Apps-Eintrag (RomPath).
    if (!make_link(menu + L"\\" + kLinkName, launcher, L"", dir)) {
        err = L"Could not create the Start menu shortcut.";
        return false;
    }
    if (desktop && !make_link(desktop_link(), launcher, L"", dir)) {
        err = L"Could not create the desktop shortcut.";
        return false;
    }
    // Apps-Eintrag: ohne ihn findet der Launcher die ROM nicht und Windows kann nicht deinstallieren.
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr) !=
        ERROR_SUCCESS) {
        err = L"Could not create the Apps entry in the registry.";
        return false;
    }
    const bool registered =
        reg_set(key, L"DisplayName", L"re-evermore") && reg_set(key, L"DisplayVersion", widen(EVERMORE_VERSION)) &&
        reg_set(key, L"Publisher", L"re-evermore") && reg_set(key, L"DisplayIcon", exe) &&
        reg_set(key, L"InstallLocation", dir) && reg_set(key, L"UninstallString", L"\"" + setup + L"\" /uninstall") &&
        reg_set(key, L"QuietUninstallString", L"\"" + setup + L"\" /S /uninstall") && reg_set(key, L"RomPath", rom) &&
        reg_set(key, L"NoModify", 1) && reg_set(key, L"NoRepair", 1);
    RegCloseKey(key);
    if (!registered) {
        err = L"Could not write the Apps entry in the registry.";
        return false;
    }
    note(L"installiert: \"" + launcher + L"\", Engine \"" + exe + L"\", ROM " + rom);
    return true;
}

// Entfernt Programm, Verknüpfungen und Apps-Eintrag. Spielstände und Einstellungen bleiben, dann auch der Ordner.
// Die ROM wird nie angefasst.
bool uninstall(std::wstring& err) {
    const std::wstring dir = install_dir();
    note(L"Deinstallieren aus " + dir);
    for (const wchar_t* name : {kExeName, kLauncherName}) {
        const std::wstring exe = dir + L"\\" + name;
        if (exists(exe) && !DeleteFileW(exe.c_str())) {
            err =
                L"Could not remove " + exe + L". Is re-evermore or its launcher still running? Close it and try again.";
            return false;
        }
    }
    DeleteFileW((dir + L"\\evermore.log").c_str());
    DeleteFileW((start_menu_dir() + L"\\" + kLinkName).c_str());
    RemoveDirectoryW(start_menu_dir().c_str());
    DeleteFileW(desktop_link().c_str());
    RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallKey);
    const std::wstring setup = dir + L"\\" + kSetupName;
    if (lstrcmpiW(self_path().c_str(), setup.c_str()) == 0) {
        // Ein laufendes Programm kann sich nicht selbst löschen: cmd wartet kurz, löscht die Kopie und den Ordner
        // (rd ohne /s scheitert, wenn noch Spielstände drin sind, und lässt ihn dann stehen).
        std::wstring cmd = L"cmd.exe /c ping -n 3 127.0.0.1 >nul & del /f /q \"" + setup + L"\" & rd \"" + dir + L"\"";
        STARTUPINFOW si = {};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi = {};
        std::vector<wchar_t> line(cmd.begin(), cmd.end());
        line.push_back(0);
        if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si,
                           &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    } else {
        DeleteFileW(setup.c_str());
        RemoveDirectoryW(dir.c_str());
    }
    note(L"deinstalliert");
    return true;
}

std::wstring status_text(const RomCheck& c, const std::wstring& rom) {
    if (rom.empty()) return L"Choose your Secret of Evermore ROM file (Europe release, .sfc or .smc).";
    switch (c.status) {
        case RomStatus::Missing:
            return L"This file cannot be read. Choose your Secret of Evermore ROM file.";
        case RomStatus::Unknown:
            return L"This is not a known Secret of Evermore ROM. re-evermore needs the Europe release.\r\nSHA1 " +
                   widen(c.sha1);
        case RomStatus::Unsupported:
            return widen(c.name) + L" is not supported yet. re-evermore needs Secret of Evermore (Europe).";
        case RomStatus::Supported:
            return L"Found " + widen(c.name) + L". Ready to install. The ROM stays where it is.";
    }
    return L"";
}

std::wstring dialog_text(HWND dlg, int id) {
    wchar_t buf[MAX_PATH] = {};
    GetDlgItemTextW(dlg, id, buf, MAX_PATH);
    return trimmed(buf);
}

void refresh(HWND dlg) {
    const std::wstring rom = dialog_text(dlg, IDC_ROM);
    const RomCheck c = rom.empty() ? RomCheck{} : check_rom_file(rom);
    SetDlgItemTextW(dlg, IDC_STATUS, status_text(c, rom).c_str());
    EnableWindow(GetDlgItem(dlg, IDOK), c.status == RomStatus::Supported);
    EnableWindow(GetDlgItem(dlg, IDC_UNINSTALL), exists(install_dir() + L"\\" + kExeName));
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

void on_install(HWND dlg) {
    const std::wstring rom = dialog_text(dlg, IDC_ROM);
    const RomCheck c = check_rom_file(rom);
    note(L"Prüfung " + rom + L": " + widen(describe(c)));
    if (c.status != RomStatus::Supported) return;
    std::wstring err;
    if (!install(rom, IsDlgButtonChecked(dlg, IDC_DESKTOP) == BST_CHECKED, err)) {
        note(L"Fehler: " + err);
        MessageBoxW(dlg, err.c_str(), L"re-evermore Setup", MB_OK | MB_ICONERROR);
        return;
    }
    refresh(dlg);
    if (MessageBoxW(
            dlg,
            (L"re-evermore " + widen(EVERMORE_VERSION) +
             L" is installed. Start it from the Start menu (re-evermore) or the desktop shortcut.\n\nStart it now?")
                .c_str(),
            L"re-evermore Setup", MB_YESNO | MB_ICONINFORMATION) == IDYES) {
        ShellExecuteW(dlg, nullptr, (install_dir() + L"\\" + kLauncherName).c_str(), nullptr, install_dir().c_str(),
                      SW_SHOWNORMAL);
        EndDialog(dlg, 0);
    }
}

void on_uninstall(HWND dlg) {
    if (MessageBoxW(dlg, L"Remove re-evermore? Your save games are kept. Your ROM is not touched.",
                    L"re-evermore Setup", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;
    std::wstring err;
    if (!uninstall(err)) {
        MessageBoxW(dlg, err.c_str(), L"re-evermore Setup", MB_OK | MB_ICONERROR);
        return;
    }
    MessageBoxW(dlg, L"re-evermore has been removed.", L"re-evermore Setup", MB_OK | MB_ICONINFORMATION);
    if (dlg) EndDialog(dlg, 0);
}

INT_PTR CALLBACK dialog_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM) {
    switch (msg) {
        case WM_INITDIALOG:
            SetWindowTextW(dlg, (L"re-evermore " + widen(EVERMORE_VERSION) + L" Setup").c_str());
            SendMessageW(dlg, WM_SETICON, ICON_BIG,
                         reinterpret_cast<LPARAM>(LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1))));
            SetDlgItemTextW(dlg, IDC_ROM, reg_get(L"RomPath").c_str());
            SetDlgItemTextW(dlg, IDC_TARGET,
                            (L"re-evermore will be installed for you only, to " + install_dir()).c_str());
            CheckDlgButton(dlg, IDC_DESKTOP, BST_CHECKED);
            refresh(dlg);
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
                    on_install(dlg);
                    return TRUE;
                case IDC_UNINSTALL:
                    on_uninstall(dlg);
                    return TRUE;
                case IDCANCEL:
                    EndDialog(dlg, 0);
                    return TRUE;
            }
            break;
    }
    return FALSE;
}

int run_quiet(const std::wstring& rom, bool desktop, bool force, bool remove) {
    std::wstring err;
    if (remove) return uninstall(err) ? 0 : (note(L"Fehler: " + err), 1);
    const RomCheck c = rom.empty() ? RomCheck{} : check_rom_file(rom);
    note(L"Prüfung " + rom + L": " + status_text(c, rom));
    if (c.status == RomStatus::Missing && !force) return 3;
    if ((c.status == RomStatus::Unknown || c.status == RomStatus::Unsupported) && !force) return 2;
    if (!install(c.status == RomStatus::Supported ? rom : L"", desktop, err)) return (note(L"Fehler: " + err), 1);
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) {
        note(L"Kommandozeile nicht lesbar");
        CoUninitialize();
        return 1;
    }
    std::wstring rom;
    bool quiet = false, desktop = false, force = false, remove = false;
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        if (lstrcmpiW(a.c_str(), L"/S") == 0)
            quiet = true;
        else if (lstrcmpiW(a.c_str(), L"/uninstall") == 0)
            remove = true;
        else if (lstrcmpiW(a.c_str(), L"/desktop") == 0)
            desktop = true;
        else if (lstrcmpiW(a.c_str(), L"/force") == 0)
            force = true;
        else if (lstrcmpiW(a.c_str(), L"/rom") == 0 && i + 1 < argc)
            rom = trimmed(argv[++i]);
    }
    LocalFree(argv);
    note(L"re-evermore-setup " + widen(EVERMORE_VERSION) + L" gestartet");
    int rc = 0;
    if (quiet) {
        rc = run_quiet(rom, desktop, force, remove);
    } else if (remove) {
        on_uninstall(nullptr);
    } else {
        DialogBoxW(inst, MAKEINTRESOURCEW(IDD_SETUP), nullptr, dialog_proc);
    }
    note(L"Ende, Code " + std::to_wstring(rc));
    CoUninitialize();
    return rc;
}

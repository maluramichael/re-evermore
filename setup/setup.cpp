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
#include <memory>
#include <string>
#include <vector>

#include "core/com_ptr.h"
#include "core/win_handle.h"
#include "platform/win32_util.h"
#include "resource.h"
#include "rom/rom_check.h"

#ifndef EVERMORE_VERSION
#define EVERMORE_VERSION "dev"
#endif

using namespace evermore;

namespace {

const wchar_t kExeName[] = L"re-evermore.exe";
const wchar_t kSetupName[] = L"re-evermore-setup.exe";
const wchar_t kLinkName[] = L"re-evermore.lnk";  // zeigt auf den Launcher
const wchar_t kLauncherName[] = L"re-evermore-launcher.exe";
// Lizenztexte neben dem Programm: Apache-2.0 mit NOTICE, dazu die Hinweise zum fremden Code (THIRD_PARTY.md).
const std::pair<int, const wchar_t*> kTexts[] = {{IDR_LICENSE, L"LICENSE.txt"},
                                                 {IDR_NOTICE, L"NOTICE.txt"},
                                                 {IDR_THIRD_PARTY, L"LICENSE-third-party.txt"},
                                                 {kFontLicenseResource, L"LICENSE-font.txt"}};

struct FileCloser {
    void operator()(FILE* f) const { std::fclose(f); }
};

void note(const std::wstring& line) {
    wchar_t tmp[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, tmp)) return;
    FILE* raw = nullptr;
    if (_wfopen_s(&raw, (std::wstring(tmp) + L"re-evermore-setup.log").c_str(), L"a, ccs=UTF-8") || !raw) return;
    const std::unique_ptr<FILE, FileCloser> f(raw);
    SYSTEMTIME t;
    GetLocalTime(&t);
    fwprintf(f.get(), L"%04u-%02u-%02u %02u:%02u:%02u %ls\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
             line.c_str());
}

// SHGetFolderPathW statt SHGetKnownFolderPath (erst ab Vista); die CSIDL-Ordner sind dieselben.
std::wstring folder(int csidl) {
    wchar_t buf[MAX_PATH] = {};
    return SUCCEEDED(SHGetFolderPathW(nullptr, csidl | CSIDL_FLAG_CREATE, nullptr, SHGFP_TYPE_CURRENT, buf)) ? buf
                                                                                                             : L"";
}

std::wstring install_dir() {
    return folder(CSIDL_LOCAL_APPDATA) + L"\\Programs\\re-evermore";
}
std::wstring start_menu_dir() {
    return folder(CSIDL_PROGRAMS) + L"\\re-evermore";
}
std::wstring desktop_link() {
    return folder(CSIDL_DESKTOPDIRECTORY) + L"\\" + kLinkName;
}

bool exists(const std::wstring& p) {
    return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES;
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
    const UniqueHandle f(
        CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!f) return false;
    DWORD written = 0;
    return WriteFile(f.get(), data, size, &written, nullptr) && written == size;
}

bool make_link(const std::wstring& lnk, const std::wstring& target, const std::wstring& args,
               const std::wstring& workdir) {
    ComPtr<IShellLinkW> sl;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&sl)))) return false;
    sl->SetPath(target.c_str());
    sl->SetArguments(args.c_str());
    sl->SetWorkingDirectory(workdir.c_str());
    sl->SetIconLocation(target.c_str(), 0);  // eigenes Icon der Engine (HANDBUCH.md Abschnitt 14)
    sl->SetDescription(L"Secret of Evermore with the re-evermore engine");
    ComPtr<IPersistFile> pf;
    return SUCCEEDED(sl.as(&pf)) && SUCCEEDED(pf->Save(lnk.c_str(), TRUE));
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
    for (const auto& kv : kTexts) {
        const auto& id = kv.first;
        const auto& name = kv.second;
        if (!write_payload(id, dir + L"\\" + name)) {
            err = L"Could not write " + dir + L"\\" + name + L".";
            return false;
        }
    }
    // Kopie des Setups zum Deinstallieren (Apps-Eintrag). Läuft das Setup schon von dort, bleibt es.
    const std::wstring setup = dir + L"\\" + kSetupName;
    if (lstrcmpiW(exe_path().c_str(), setup.c_str()) != 0 && !CopyFileW(exe_path().c_str(), setup.c_str(), FALSE)) {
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
    HKEY raw_key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_WRITE, nullptr, &raw_key, nullptr) !=
        ERROR_SUCCESS) {
        err = L"Could not create the Apps entry in the registry.";
        return false;
    }
    const UniqueRegKey owned(raw_key);
    HKEY key = owned.get();
    const bool registered =
        reg_set(key, L"DisplayName", L"re-evermore") && reg_set(key, L"DisplayVersion", widen(EVERMORE_VERSION)) &&
        reg_set(key, L"Publisher", L"re-evermore") && reg_set(key, L"DisplayIcon", exe) &&
        reg_set(key, L"InstallLocation", dir) && reg_set(key, L"UninstallString", L"\"" + setup + L"\" /uninstall") &&
        reg_set(key, L"QuietUninstallString", L"\"" + setup + L"\" /S /uninstall") && reg_set(key, L"RomPath", rom) &&
        reg_set(key, L"NoModify", 1) && reg_set(key, L"NoRepair", 1);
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
    for (const auto& text : kTexts) DeleteFileW((dir + L"\\" + text.second).c_str());
    DeleteFileW((start_menu_dir() + L"\\" + kLinkName).c_str());
    RemoveDirectoryW(start_menu_dir().c_str());
    DeleteFileW(desktop_link().c_str());
    RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallKey);
    const std::wstring setup = dir + L"\\" + kSetupName;
    if (lstrcmpiW(exe_path().c_str(), setup.c_str()) == 0) {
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
            const UniqueHandle thread(pi.hThread), process(pi.hProcess);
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

void refresh(HWND dlg) {
    const std::wstring rom = dialog_text(dlg, IDC_ROM);
    const RomCheck c = rom.empty() ? RomCheck{} : check_rom_file(rom);
    SetDlgItemTextW(dlg, IDC_STATUS, status_text(c, rom).c_str());
    EnableWindow(GetDlgItem(dlg, IDOK), c.status == RomStatus::Supported);
    EnableWindow(GetDlgItem(dlg, IDC_UNINSTALL), exists(install_dir() + L"\\" + kExeName));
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
    switch (msg) {  // NOLINT(bugprone-switch-missing-default-case): Rest: FALSE
        case WM_INITDIALOG:
            SetWindowTextW(dlg, (L"re-evermore " + widen(EVERMORE_VERSION) + L" Setup").c_str());
            SendMessageW(dlg, WM_SETICON, ICON_BIG,
                         reinterpret_cast<LPARAM>(LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1))));
            SetDlgItemTextW(dlg, IDC_ROM, read_user_registry(kUninstallKey, L"RomPath").c_str());
            SetDlgItemTextW(dlg, IDC_TARGET,
                            (L"re-evermore will be installed for you only, to " + install_dir()).c_str());
            CheckDlgButton(dlg, IDC_DESKTOP, BST_CHECKED);
            refresh(dlg);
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
    const auto args = command_line_args();
    if (!args) {
        note(L"Kommandozeile nicht lesbar");
        CoUninitialize();
        return 1;
    }
    std::wstring rom;
    bool quiet = false, desktop = false, force = false, remove = false;
    for (std::size_t i = 0; i < args->size(); ++i) {
        const std::wstring& a = (*args)[i];
        if (lstrcmpiW(a.c_str(), L"/S") == 0)
            quiet = true;
        else if (lstrcmpiW(a.c_str(), L"/uninstall") == 0)
            remove = true;
        else if (lstrcmpiW(a.c_str(), L"/desktop") == 0)
            desktop = true;
        else if (lstrcmpiW(a.c_str(), L"/force") == 0)
            force = true;
        else if (lstrcmpiW(a.c_str(), L"/rom") == 0 && i + 1 < args->size())
            rom = trimmed((*args)[++i]);
    }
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

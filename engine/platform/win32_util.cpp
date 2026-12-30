#include "platform/win32_util.h"

#include <commdlg.h>
#include <shellapi.h>  // nach windows.h, braucht dessen Typen

#include <fstream>

namespace evermore {
namespace {

struct LocalFreer {
    // NOLINTNEXTLINE(bugprone-multi-level-implicit-pointer-conversion): LocalFree nimmt void*.
    void operator()(wchar_t** p) const { LocalFree(p); }
};

}  // namespace

std::wstring exe_path() {
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::wstring(buf, n);
}

std::wstring exe_dir() {
    const std::wstring p = exe_path();
    const std::size_t cut = p.find_last_of(L"\\/");
    return cut == std::wstring::npos ? L"." : p.substr(0, cut);
}

std::string system_name() {
    // RtlGetVersion tells the truth; GetVersionEx answers what the manifest asks for.
    using GetVersion = LONG(WINAPI*)(OSVERSIONINFOW*);
    const auto get = reinterpret_cast<GetVersion>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW v = {};
    v.dwOSVersionInfoSize = sizeof(v);
    if (!get || get(&v) != 0) return "Windows";
    std::string name = "Windows " + std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion) + "." +
                       std::to_string(v.dwBuildNumber);
    if (v.szCSDVersion[0]) name += " " + narrow(v.szCSDVersion);
    return name;
}

std::wstring environment_variable(const wchar_t* name) {
    const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);  // Länge samt 0, 0 wenn sie fehlt
    if (n == 0) return {};
    std::wstring v(n, L'\0');
    const DWORD got = GetEnvironmentVariableW(name, v.data(), n);
    if (got == 0 || got >= n) return {};
    v.resize(got);
    return v;
}

std::optional<std::uint64_t> file_bytes(const std::filesystem::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA data = {};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data) ||
        (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
        return std::nullopt;
    return (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}

std::optional<std::vector<std::wstring>> command_line_args() {
    int argc = 0;
    const std::unique_ptr<wchar_t*, LocalFreer> argv(CommandLineToArgvW(GetCommandLineW(), &argc));
    if (!argv) return std::nullopt;
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.emplace_back(argv.get()[i]);
    return args;
}

void show_message(const std::wstring& text) {
    MessageBoxW(nullptr, text.c_str(), L"re-evermore", MB_OK | MB_ICONWARNING);
}

void wait_for_message(int ms) {
    MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(ms), QS_ALLINPUT);
}

std::wstring dialog_text(HWND dlg, int id) {
    wchar_t buf[MAX_PATH] = {};
    GetDlgItemTextW(dlg, id, buf, MAX_PATH);
    return trimmed(buf);
}

void browse_rom(HWND dlg, int edit_id) {
    wchar_t path[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = dlg;
    ofn.lpstrFilter = L"SNES ROM (*.sfc;*.smc)\0*.sfc;*.smc\0All files\0*.*\0";
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrTitle = L"Choose your Secret of Evermore ROM";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    if (GetOpenFileNameW(&ofn)) SetDlgItemTextW(dlg, edit_id, path);
}

std::wstring read_user_registry(const wchar_t* key, const wchar_t* name) {
    HKEY raw = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_READ, &raw) != ERROR_SUCCESS) return L"";
    const UniqueRegKey k(raw);
    wchar_t buf[MAX_PATH] = {};
    DWORD size = sizeof(buf) - sizeof(wchar_t), type = 0;
    const LONG r = RegQueryValueExW(k.get(), name, nullptr, &type, reinterpret_cast<BYTE*>(buf), &size);
    return r == ERROR_SUCCESS && type == REG_SZ ? buf : L"";
}

}  // namespace evermore

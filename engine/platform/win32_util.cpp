#include "platform/win32_util.h"

#include <shellapi.h>  // nach windows.h, braucht dessen Typen

#include <fstream>

namespace evermore {
namespace {

struct LocalFreer {
    // NOLINTNEXTLINE(bugprone-multi-level-implicit-pointer-conversion): LocalFree nimmt void*.
    void operator()(wchar_t** p) const { LocalFree(p); }
};

}  // namespace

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

}  // namespace evermore

// Die Betriebssystem-Helfer aus platform/win32_util.h für macOS und Linux: Umgebung und Kommandozeile.
#include <sys/utsname.h>
#ifdef __APPLE__
#include <crt_externs.h>
#include <sys/sysctl.h>
#endif

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <thread>

#include "platform/win32_util.h"
#include "re/sdl/window.h"

namespace evermore {

std::string system_name() {
    utsname u = {};
    if (uname(&u) != 0) return "unknown";
#ifdef __APPLE__
    // Players know the macOS version, not the Darwin one.
    char version[32] = {};
    std::size_t size = sizeof(version) - 1;
    if (sysctlbyname("kern.osproductversion", version, &size, nullptr, 0) == 0)
        return "macOS " + std::string(version) + " " + u.machine;
#endif
    return std::string(u.sysname) + " " + u.release + " " + u.machine;
}

std::wstring environment_variable(const wchar_t* name) {
    const char* v = std::getenv(narrow(name).c_str());
    return v ? widen(v) : std::wstring();
}

std::wstring user_data_dir() {
#ifndef __APPLE__
    // XDG Base Directory Specification: a relative or empty value counts as unset.
    const std::wstring xdg = environment_variable(L"XDG_DATA_HOME");
    if (xdg.rfind(L'/', 0) == 0) return xdg;
#endif
    const std::wstring home = environment_variable(L"HOME");
    if (home.empty()) return {};
#ifdef __APPLE__
    return home + L"/Library/Application Support";
#else
    return home + L"/.local/share";
#endif
}

void show_message(const std::wstring& text) {
    re::sdl::show_error_box("re-evermore", narrow(text).c_str());
}

void wait_for_message(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

std::optional<std::vector<std::wstring>> command_line_args() {
#ifdef __APPLE__
    const int argc = *_NSGetArgc();
    char** argv = *_NSGetArgv();
    if (!argv) return std::nullopt;
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.push_back(widen(argv[i]));
    return args;
#else
    // Every argument ends with a 0, the first is the program.
    std::ifstream in("/proc/self/cmdline", std::ios::binary);
    std::vector<std::wstring> args;
    std::string arg;
    if (!std::getline(in, arg, '\0')) return std::nullopt;
    while (std::getline(in, arg, '\0')) args.push_back(widen(arg));
    return args;
#endif
}

}  // namespace evermore

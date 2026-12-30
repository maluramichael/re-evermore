// Die Betriebssystem-Helfer aus platform/win32_util.h für macOS und Linux: Pfad der Exe, Umgebung, Dateien,
// Kommandozeile.
#include <sys/utsname.h>
#ifdef __APPLE__
#include <crt_externs.h>
#include <mach-o/dyld.h>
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

std::wstring exe_path() {
#ifdef __APPLE__
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);  // liefert die nötige Größe samt 0
    std::string buf(size, '\0');
    if (_NSGetExecutablePath(buf.data(), &size) != 0) return {};
    buf.resize(buf.find('\0'));
    std::error_code ec;
    const std::filesystem::path real = std::filesystem::canonical(buf, ec);  // Verknüpfungen und ".." auflösen
    return widen((ec ? std::filesystem::path(buf) : real).string());
#else
    std::error_code ec;
    const std::filesystem::path real = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::wstring() : widen(real.string());
#endif
}

std::wstring exe_dir() {
    const std::wstring p = exe_path();
    const std::size_t cut = p.find_last_of(L'/');
    return cut == std::wstring::npos ? L"." : p.substr(0, cut);
}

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
    if (home.empty()) return home;
#ifdef __APPLE__
    return home + L"/Library/Application Support";
#else
    return home + L"/.local/share";
#endif
}

std::optional<std::uint64_t> file_bytes(const std::filesystem::path& path) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec) return std::nullopt;
    const std::uintmax_t n = std::filesystem::file_size(path, ec);
    if (ec) return std::nullopt;
    return static_cast<std::uint64_t>(n);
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

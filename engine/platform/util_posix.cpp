// Die Betriebssystem-Helfer aus platform/win32_util.h für macOS: Pfad der Exe, Umgebung, Dateien, Kommandozeile.
#include <crt_externs.h>
#include <mach-o/dyld.h>

#include <chrono>
#include <cstdlib>
#include <limits>
#include <thread>

#include "platform/win32_util.h"
#include "re/filesystem.h"
#include "re/optional.h"
#include "re/sdl/window.h"

namespace evermore {

std::wstring exe_path() {
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);  // liefert die nötige Größe samt 0
    std::string buf(size, '\0');
    if (_NSGetExecutablePath(&buf[0], &size) != 0) return {};
    buf.resize(buf.find('\0'));
    std::error_code ec;
    const re::fs::path real = re::fs::canonical(buf, ec);  // Verknüpfungen und ".." auflösen
    return widen((ec ? re::fs::path(buf) : real).string());
}

std::wstring exe_dir() {
    const std::wstring p = exe_path();
    const std::size_t cut = p.find_last_of(L'/');
    return cut == std::wstring::npos ? L"." : p.substr(0, cut);
}

std::wstring environment_variable(const wchar_t* name) {
    const char* v = std::getenv(narrow(name).c_str());
    return v ? widen(v) : std::wstring();
}

re::optional<std::uint64_t> file_bytes(const re::fs::path& path) {
    std::error_code ec;
    if (!re::fs::is_regular_file(path, ec) || ec) return re::nullopt;
    const std::uintmax_t n = re::fs::file_size(path, ec);
    if (ec) return re::nullopt;
    return static_cast<std::uint64_t>(n);
}

void show_message(const std::wstring& text) {
    re::sdl::show_error_box("re-evermore", narrow(text).c_str());
}

void wait_for_message(int ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

re::optional<std::vector<std::wstring>> command_line_args() {
    const int argc = *_NSGetArgc();
    char** argv = *_NSGetArgv();
    if (!argv) return re::nullopt;
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.push_back(widen(argv[i]));
    return args;
}

}  // namespace evermore

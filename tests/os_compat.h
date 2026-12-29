#pragma once
// Die paar Betriebssystemaufrufe, die Testfälle direkt benutzen, auch auf macOS: unter Windows windows.h, sonst kleine
// Gegenstücke mit denselben Namen und Bedeutungen (nur Tests; die Engine geht über platform/).
#include "platform/os.h"

#ifndef _WIN32
#include <time.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

#include <SDL.h>

#include "core/utf8.h"

constexpr DWORD MAX_PATH = 1024;
constexpr DWORD INVALID_FILE_ATTRIBUTES = 0xFFFFFFFFu;
constexpr DWORD FILE_ATTRIBUTE_DIRECTORY = 0x10;

inline DWORD GetCurrentProcessId() {
    return static_cast<DWORD>(getpid());
}

// HWND ist auf macOS der SDL_Window*.
inline bool IsWindowVisible(HWND window) {
    return window && (SDL_GetWindowFlags(static_cast<SDL_Window*>(window)) & SDL_WINDOW_SHOWN) != 0;
}

inline void Sleep(DWORD ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

// Länge des Wertes ohne 0, 0 wenn die Variable fehlt oder nicht hineinpasst (wie Windows bei zu kleinem Puffer: dann
// die nötige Größe, hier ebenfalls > size).
inline DWORD GetEnvironmentVariableA(const char* name, char* buf, DWORD size) {
    const char* v = std::getenv(name);
    if (!v) return 0;
    const std::size_t n = std::strlen(v);
    if (n + 1 > size) return static_cast<DWORD>(n + 1);
    std::memcpy(buf, v, n + 1);
    return static_cast<DWORD>(n);
}

inline DWORD GetEnvironmentVariableW(const wchar_t* name, wchar_t* buf, DWORD size) {
    const std::wstring v =
        evermore::widen(std::getenv(evermore::narrow(name).c_str()) ? std::getenv(evermore::narrow(name).c_str()) : "");
    if (!std::getenv(evermore::narrow(name).c_str())) return 0;
    if (v.size() + 1 > size) return static_cast<DWORD>(v.size() + 1);
    std::wmemcpy(buf, v.c_str(), v.size() + 1);
    return static_cast<DWORD>(v.size());
}

// value == nullptr löscht die Variable.
inline bool SetEnvironmentVariableA(const char* name, const char* value) {
    return (value ? setenv(name, value, 1) : unsetenv(name)) == 0;
}

inline DWORD GetFileAttributesW(const wchar_t* path) {
    std::error_code ec;
    const std::filesystem::path p{std::wstring(path)};
    if (!std::filesystem::exists(p, ec)) return INVALID_FILE_ATTRIBUTES;
    return std::filesystem::is_directory(p, ec) ? FILE_ATTRIBUTE_DIRECTORY : 0x80;
}

inline DWORD GetTempPathW(DWORD size, wchar_t* buf) {
    std::wstring t = std::filesystem::temp_directory_path().wstring() + L"/";
    if (t.size() + 1 > size) return static_cast<DWORD>(t.size() + 1);
    std::wmemcpy(buf, t.c_str(), t.size() + 1);
    return static_cast<DWORD>(t.size());
}

inline int _wfopen_s(std::FILE** f, const wchar_t* path, const wchar_t* mode) {
    *f = std::fopen(evermore::narrow(path).c_str(), evermore::narrow(mode).c_str());
    return *f ? 0 : 1;
}
#endif

#ifndef _WIN32
inline int _wfopen_s(std::FILE** f, const char* path, const wchar_t* mode) {
    *f = std::fopen(path, evermore::narrow(mode).c_str());
    return *f ? 0 : 1;
}

inline int _fseeki64(std::FILE* f, long long offset, int origin) {
    return fseeko(f, static_cast<off_t>(offset), origin);
}

inline long long _ftelli64(std::FILE* f) {
    return static_cast<long long>(ftello(f));
}

inline bool DeleteFileW(const wchar_t* path) {
    std::error_code ec;
    return std::filesystem::remove(std::filesystem::path(std::wstring(path)), ec);
}

// Legt eine leere Datei "<dir>/<prefix>XXXX" an und schreibt den Pfad nach out (MAX_PATH Zeichen).
inline UINT GetTempFileNameW(const wchar_t* dir, const wchar_t* prefix, UINT, wchar_t* out) {
    std::string tmpl = evermore::narrow(std::wstring(dir) + L"/" + prefix) + "XXXXXX";
    const int fd = mkstemp(tmpl.data());
    if (fd < 0) return 0;
    close(fd);
    const std::wstring w = evermore::widen(tmpl);
    std::wmemcpy(out, w.c_str(), w.size() + 1);
    return 1;
}
#endif

// CPU time of the calling thread in milliseconds: unlike a wall clock it stands still while other programs have the
// core. Windows counts in steps of about 16 ms. Not std::clock: that is wall time with MSVC.
inline double thread_cpu_ms() {
#ifdef _WIN32
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user)) return 0;
    const auto ticks = [](const FILETIME& t) {
        return static_cast<double>(t.dwHighDateTime) * 4294967296.0 + static_cast<double>(t.dwLowDateTime);
    };
    return (ticks(kernel) + ticks(user)) / 10000.0;  // in steps of 100 ns
#else
    timespec t{};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t) != 0) return 0;
    return static_cast<double>(t.tv_sec) * 1000.0 + static_cast<double>(t.tv_nsec) / 1000000.0;
#endif
}

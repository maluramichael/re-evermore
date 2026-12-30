#pragma once
// Small helpers of the operating system that engine, launcher, setup and tests share: program folder, environment,
// files, command line and messages. On every platform (win32_util.cpp, util_posix.cpp).
#include "platform/os.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "core/utf8.h"  // widen, narrow

namespace evermore {

// The folder of the program as a path (re::executable_dir is UTF-8).
std::filesystem::path program_folder();

// The system this runs on, for the log: name, version and, where it says something, the processor.
std::string system_name();

// Wert einer Umgebungsvariable; leer, wenn sie fehlt (oder länger als 32767 Zeichen wäre).
std::wstring environment_variable(const wchar_t* name);
#ifndef _WIN32
// Folder for the program's own data: macOS ~/Library/Application Support, Linux the XDG data folder. Empty without
// HOME.
std::wstring user_data_dir();
#endif

// Datei name im Ordner der Exe (mit dem Pfadtrenner der Plattform).
std::wstring exe_file(const wchar_t* name);

// Meldung für den Benutzer (Windows: Hinweisfenster, macOS: Fehlerausgabe und SDL-Hinweisfenster).
void show_message(const std::wstring& text);
// Höchstens ms warten, unter Windows vorzeitig, wenn eine Fensternachricht kommt.
void wait_for_message(int ms);

// Ohne Leerzeichen und Anführungszeichen an beiden Enden (Pfade aus Eingabefeldern und Kommandozeilen).
std::wstring trimmed(std::wstring s);

// Ein Argument so in Anführungszeichen, dass CommandLineToArgvW (also command_line_args) genau value zurückgibt:
// Anführungszeichen werden maskiert, Backslashes davor und vor dem schließenden Zeichen verdoppelt.
std::wstring quote_argument(std::wstring_view value);

// Argumente der Kommandozeile ohne den Programmnamen; leer (nullopt), wenn Windows sie nicht zerlegen kann.
std::optional<std::vector<std::wstring>> command_line_args();

}  // namespace evermore

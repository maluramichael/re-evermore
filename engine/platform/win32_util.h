#pragma once
// Kleine Betriebssystem-Helfer, die Engine, Launcher, Setup und Tests gemeinsam brauchen: Pfad der Exe, UTF-8/UTF-16,
// Kommandozeile, Dialogtexte, ROM-Auswahl und der Apps-Eintrag des Setups. Eine Stelle statt je einer Kopie. Pfad,
// Umgebung, Dateien und Kommandozeile gibt es auf jeder Plattform (win32_util.cpp, util_posix.cpp); Dialoge und
// Registry nur unter Windows.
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

// Apps-Eintrag (Programme und Features) unter HKEY_CURRENT_USER; das Setup schreibt ihn, der Launcher liest daraus
// den ROM-Pfad (RomPath).
inline constexpr wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\re-evermore";

// Voller Pfad der laufenden Exe und ihr Ordner (ohne abschließenden Backslash; "." wenn er nicht zu ermitteln ist).
std::wstring exe_path();
std::wstring exe_dir();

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

// Ganze Datei als Bytes; false, wenn sie fehlt oder nicht ganz lesbar ist.
bool read_file_bytes(const std::filesystem::path& path, std::vector<std::uint8_t>& out);
// Größe der Datei in Bytes, leer, wenn sie sich nicht öffnen lässt. Nicht std::filesystem::file_size: sein MSVC-Header
// löst im Lint eine Falschmeldung aus (clang-analyzer EnumCastOutOfRange).
std::optional<std::uint64_t> file_bytes(const std::filesystem::path& path);

// Ohne Leerzeichen und Anführungszeichen an beiden Enden (Pfade aus Eingabefeldern und Kommandozeilen).
std::wstring trimmed(std::wstring s);

// Ein Argument so in Anführungszeichen, dass CommandLineToArgvW (also command_line_args) genau value zurückgibt:
// Anführungszeichen werden maskiert, Backslashes davor und vor dem schließenden Zeichen verdoppelt.
std::wstring quote_argument(std::wstring_view value);

// Argumente der Kommandozeile ohne den Programmnamen; leer (nullopt), wenn Windows sie nicht zerlegen kann.
std::optional<std::vector<std::wstring>> command_line_args();

#ifdef _WIN32
// Text eines Dialogfelds, getrimmt (höchstens MAX_PATH Zeichen).
std::wstring dialog_text(HWND dlg, int id);
// Dateiauswahl für die ROM (.sfc, .smc); die gewählte Datei landet im Feld edit_id. Abbrechen ändert nichts.
void browse_rom(HWND dlg, int edit_id);

// Zeichenkette name unter HKEY_CURRENT_USER\key; leer, wenn Schlüssel oder Wert fehlen oder kein REG_SZ sind.
std::wstring read_user_registry(const wchar_t* key, const wchar_t* name);

struct RegKeyCloser {
    void operator()(HKEY k) const { RegCloseKey(k); }
};
// Geöffneter Registry-Schlüssel, schließt sich selbst.
using UniqueRegKey = std::unique_ptr<std::remove_pointer_t<HKEY>, RegKeyCloser>;
#endif

}  // namespace evermore

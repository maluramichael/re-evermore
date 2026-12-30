#pragma once
// Einstellungsdateien (evermore.ini, launcher.ini): Abschnitt, Schlüssel, Wert. Unter Windows sitzt
// GetPrivateProfileString dahinter (ini_win32.cpp), sonst ein kleiner Leser mit denselben Regeln (ini_posix.cpp):
// Abschnitte und Schlüssel ohne Rücksicht auf Groß- und Kleinschreibung, Werte ohne Leerzeichen am Rand und ohne ein
// Paar Anführungszeichen, Zeilen mit ; oder # am Anfang sind Kommentare. Schreiben ändert nur die eine Zeile,
// unbekannte Schlüssel und Kommentare bleiben.
#include <string>

namespace evermore {

// Wert von [section] key in file; fallback, wenn Datei, Abschnitt oder Schlüssel fehlen.
std::wstring ini_read(const std::wstring& file, const wchar_t* section, const wchar_t* key,
                      const wchar_t* fallback = L"");
// Ganzzahl; fallback, wenn der Wert fehlt oder keine Zahl ist.
int ini_read_int(const std::wstring& file, const wchar_t* section, const wchar_t* key, int fallback);
// Schreibt [section] key = value (legt Datei und Abschnitt an). false, wenn die Datei nicht beschreibbar ist.
bool ini_write(const std::wstring& file, const wchar_t* section, const wchar_t* key, const std::wstring& value);
// Makes the file, also a new one, hold any character before a value outside the code page goes in: Windows turns it
// into UTF-16, which its profile functions read in full. Elsewhere the files are UTF-8 already. false if not written.
bool ini_make_unicode(const std::wstring& file);

}  // namespace evermore

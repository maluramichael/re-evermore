#pragma once
// Gemeinsame Hilfen der Testfälle: ROM laden, Dateien lesen, Abzugsordner finden und fehlende Abzüge als übersprungen
// melden (skip(), check.h).
//
// Zeichensatz: main bekommt rom_dir als char** im ANSI-Zeichensatz des Systems (evermore_test hat kein UTF-8-Manifest),
// und genauso lesen GetFileAttributesA, fopen und die Umgebungsvariablen. Deshalb gehen alle Pfade hier über
// std::filesystem::path, das schmale Zeichenketten ebenfalls im ANSI-Zeichensatz nach UTF-16 umwandelt; nie Byte für
// Byte (std::wstring(s.begin(), s.end()) zerlegt Umlaute).
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "scene/sound_command.h"

namespace evermore::test {

// Dateiname der unterstützten ROM im ROM-Ordner.
inline constexpr char kEuropeRomName[] = "Secret of Evermore (Europe).sfc";

// <rom_dir>/<name> als Pfad.
std::filesystem::path rom_file(const std::string& rom_dir, const std::string& name = kEuropeRomName);

// Kopflose Bytes der Europa-ROM (engine/rom load_rom); leer, wenn sie fehlt oder nicht die Europa-Fassung ist.
std::vector<std::uint8_t> load_europe_rom(const std::string& rom_dir);

// Ganze Datei; false, wenn sie fehlt oder nicht ganz lesbar ist.
bool read_file(const std::filesystem::path& path, std::vector<std::uint8_t>& out);

// Ordner mit lokalen Abzügen: die Umgebungsvariable env, wenn gesetzt, sonst <rom_dir>/../<sub>.
std::filesystem::path dump_dir(const std::string& rom_dir, const char* env, const std::filesystem::path& sub);

// true, wenn path existiert. Sonst meldet es den laufenden Fall mit skip() als übersprungen (what und Pfad im Text)
// und gibt false; der Fall kehrt dann zurück: if (!require_dump(p, "PPU-Abzüge")) return;
bool require_dump(const std::filesystem::path& path, const std::string& what);

// Kommandos der SNES-CPU an den Tontreiber aus einem Port-Protokoll (Zeilen "frame=F port=P value=V ..."): je
// Schreibzugriff auf Port 3 eines, mit den zuletzt geschriebenen Ports 0 und 1, für Bilder from bis vor end. Ohne die
// Kommandos, die engine/audio zu einem Lied selbst schickt (Hochladen $0E, $02, Start $06). Leer ohne Datei.
std::vector<SoundCommand> load_port_commands(const std::filesystem::path& path, int from, int end);

}  // namespace evermore::test

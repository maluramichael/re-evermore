#pragma once
// Einfaches Protokoll: Zeilen nach stderr und, wenn gesetzt, in eine Datei (evermore.log neben der Exe).
#include <string>

namespace evermore {

void log_open(const std::wstring& path);
void log_line(const std::string& text);

// The start in named steps, and the line that closes the log: what was reached, also when the program dies or gives up.
void log_step(const char* name);
void log_end(int exit_code);

}  // namespace evermore

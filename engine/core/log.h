#pragma once
// Einfaches Protokoll: Zeilen nach stderr und, wenn gesetzt, in eine Datei (evermore.log neben der Exe).
#include <string>

namespace evermore {

void log_open(const std::wstring& path);
void log_line(const std::string& text);

}  // namespace evermore

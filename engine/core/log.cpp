#include "core/log.h"

#include <cstdio>

namespace evermore {
namespace {
FILE* g_file = nullptr;
}

void log_open(const std::wstring& path) {
    if (g_file) std::fclose(g_file);
    if (_wfopen_s(&g_file, path.c_str(), L"wb") != 0) g_file = nullptr;
}

void log_line(const std::string& text) {
    std::fprintf(stderr, "%s\n", text.c_str());
    if (g_file) {
        std::fprintf(g_file, "%s\r\n", text.c_str());
        std::fflush(g_file);
    }
}

}  // namespace evermore

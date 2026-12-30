#pragma once
// The game's log lines as std::string on top of re/log.h. On Windows re::log_line writes to the file and the debugger
// only; tools/autopilot_sweep.py also reads the lines from stderr.
#include <cstdio>
#include <string>

#include "re/log.h"

namespace evermore {

inline void log_line(const std::string& text) {
#ifdef _WIN32
    std::fprintf(stderr, "%s\n", text.c_str());
#endif
    re::log_line("%s", text.c_str());
}

}  // namespace evermore

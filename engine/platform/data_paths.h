#pragma once

#include <string>

#include "re/file.h"
#include "re/user_dir.h"

namespace evermore {

inline constexpr char kAppId[] = "re-evermore";

inline std::string game_log_file(const std::string& program_dir) {
    return re::join_path(re::data_dir(kAppId, program_dir), "evermore.log");
}

}  // namespace evermore

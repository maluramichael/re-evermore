#pragma once
// Ersatz für starts_with und ends_with (C++20) von std::string und re::string_view.
#include "re/string_view.h"

namespace evermore {

inline bool starts_with(re::string_view s, re::string_view prefix) {
    return s.substr(0, prefix.size()) == prefix;
}
inline bool starts_with(re::wstring_view s, re::wstring_view prefix) {
    return s.substr(0, prefix.size()) == prefix;
}
inline bool ends_with(re::string_view s, re::string_view suffix) {
    return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

}  // namespace evermore

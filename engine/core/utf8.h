#pragma once
// UTF-8 <-> wchar_t (Windows: UTF-16, else UTF-32): Windows paths and texts are UTF-16, log, ROM texts and
// error texts UTF-8. Lives in core so that lower layers (gfx, rom) can convert too without including platform.
#include <string>
#include <string_view>

namespace evermore {

std::wstring widen(std::string_view utf8);
std::string narrow(std::wstring_view wide);

}  // namespace evermore

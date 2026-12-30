#pragma once
// What re-evermore-setup.exe carries (setup/CMakeLists.txt puts these files into its resources) and the names it
// writes them under: our two programs and the licence texts, nothing of the original. tests/test_reports.cpp checks it.
#include <utility>

#include "resource.h"

namespace evermore {

inline constexpr wchar_t kExeName[] = L"re-evermore.exe";
inline constexpr wchar_t kLauncherName[] = L"re-evermore-launcher.exe";

inline constexpr std::pair<int, const wchar_t*> kPrograms[] = {{IDR_PAYLOAD, kExeName},
                                                               {IDR_LAUNCHER, kLauncherName}};
// Licence texts beside the program: Apache-2.0 with NOTICE, and those of the code of others (THIRD_PARTY.md).
inline constexpr std::pair<int, const wchar_t*> kTexts[] = {{IDR_LICENSE, L"LICENSE.txt"},
                                                            {IDR_NOTICE, L"NOTICE.txt"},
                                                            {IDR_THIRD_PARTY, L"LICENSE-third-party.txt"},
                                                            {kFontLicenseResource, L"LICENSE-font.txt"}};

}  // namespace evermore

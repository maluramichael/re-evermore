#pragma once
// evermore.ini and launcher.ini through re::IniFile of anvil, the class the launcher writes them with. A file without a
// byte order mark is in the code page (as earlier releases wrote it on Windows), elsewhere that is UTF-8.
#include <filesystem>
#include <string>

#include "core/utf8.h"
#include "platform/data_paths.h"
#include "re/file.h"
#include "re/ini.h"
#include "re/user_dir.h"

namespace evermore {

inline std::filesystem::path settings_file(const std::filesystem::path& file) {
    const std::string folder = file.parent_path().u8string();
    const std::string name = file.filename().u8string();
    return std::filesystem::u8path(re::data_file(kAppId, folder, name));
}

inline re::IniFile load_settings(const std::filesystem::path& file) {
    re::IniFile ini(true);
    ini.load(narrow(settings_file(file).wstring()));
    return ini;
}

// "" when the file, the section or the key is missing.
inline std::string read_setting(const std::filesystem::path& file, const char* section, const char* key) {
    return load_settings(file).get(section, key).value_or("");
}

// Changes one line and keeps the rest. false: not written. A file that is there but cannot be read is left alone.
inline bool write_setting(const std::filesystem::path& file, const char* section, const char* key,
                          const std::string& value) {
    const std::string path = narrow(settings_file(file).wstring());
    re::IniFile ini(true);
    if (!ini.load(path) && re::file_exists(path)) return false;
    if (!ini.set(section, key, value)) return false;
    if (ini.save(path)) return true;
    const std::string fallback =
        re::join_path(re::data_dir(kAppId, file.parent_path().u8string()), file.filename().u8string());
    return fallback != path && ini.save(fallback);
}

}  // namespace evermore

#include "platform/ini.h"

#include <filesystem>
#include <fstream>
#include <vector>

#include "platform/os.h"
#include "platform/win32_util.h"

namespace evermore {

std::wstring ini_read(const std::wstring& file, const wchar_t* section, const wchar_t* key, const wchar_t* fallback) {
    std::wstring buf(4096, L'\0');
    const DWORD n =
        GetPrivateProfileStringW(section, key, fallback, buf.data(), static_cast<DWORD>(buf.size()), file.c_str());
    buf.resize(n);
    return buf;
}

int ini_read_int(const std::wstring& file, const wchar_t* section, const wchar_t* key, int fallback) {
    return static_cast<int>(GetPrivateProfileIntW(section, key, fallback, file.c_str()));
}

bool ini_write(const std::wstring& file, const wchar_t* section, const wchar_t* key, const std::wstring& value) {
    return WritePrivateProfileStringW(section, key, value.c_str(), file.c_str()) != FALSE;
}

bool ini_make_unicode(const std::wstring& file) {
    std::vector<std::uint8_t> bytes;
    std::error_code ec;
    if (!read_file_bytes(file, bytes) && std::filesystem::exists(file, ec)) return false;
    if (bytes.size() >= 2 && bytes[0] == 0xFF && bytes[1] == 0xFE) return true;
    const bool utf8 = bytes.size() >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF;
    const std::size_t skip = utf8 ? 3 : 0;
    const char* const text = reinterpret_cast<const char*>(bytes.data()) + skip;
    const int size = static_cast<int>(bytes.size() - skip);
    const UINT code_page = utf8 ? CP_UTF8 : CP_ACP;
    std::wstring wide(1, L'\xFEFF');  // the byte order mark
    if (size > 0) {
        const int n = MultiByteToWideChar(code_page, 0, text, size, nullptr, 0);
        wide.resize(1 + static_cast<std::size_t>(n));
        MultiByteToWideChar(code_page, 0, text, size, wide.data() + 1, n);
    }
    // Written beside it first: a player's settings survive a full disk.
    const std::filesystem::path temp = file + L".new";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(wide.data()),
                  static_cast<std::streamsize>(wide.size() * sizeof(wchar_t)));
        if (!out) return false;
    }
    return MoveFileExW(temp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
}

}  // namespace evermore

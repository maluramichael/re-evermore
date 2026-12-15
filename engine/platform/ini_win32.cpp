#include "platform/ini.h"

#include "platform/os.h"

namespace evermore {

std::wstring ini_read(const std::wstring& file, const wchar_t* section, const wchar_t* key, const wchar_t* fallback) {
    std::wstring buf(4096, L'\0');
    const DWORD n = GetPrivateProfileStringW(section, key, fallback, buf.data(), static_cast<DWORD>(buf.size()),
                                             file.c_str());
    buf.resize(n);
    return buf;
}

int ini_read_int(const std::wstring& file, const wchar_t* section, const wchar_t* key, int fallback) {
    return static_cast<int>(GetPrivateProfileIntW(section, key, fallback, file.c_str()));
}

bool ini_write(const std::wstring& file, const wchar_t* section, const wchar_t* key, const std::wstring& value) {
    return WritePrivateProfileStringW(section, key, value.c_str(), file.c_str()) != FALSE;
}

}  // namespace evermore

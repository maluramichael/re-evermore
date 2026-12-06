#include "support.h"

#include <windows.h>

#include <cstdio>
#include <memory>

#include "check.h"
#include "rom/rom_check.h"

namespace evermore::test {
namespace {

struct FileCloser {
    void operator()(FILE* f) const { std::fclose(f); }
};

}  // namespace

std::filesystem::path rom_file(const std::string& rom_dir, const std::string& name) {
    return std::filesystem::path(rom_dir) / name;
}

std::vector<std::uint8_t> load_europe_rom(const std::string& rom_dir) {
    std::vector<std::uint8_t> rom;
    load_rom(rom_file(rom_dir).wstring(), rom);
    return rom;
}

bool read_file(const std::filesystem::path& path, std::vector<std::uint8_t>& out) {
    out.clear();
    FILE* raw = nullptr;
    if (_wfopen_s(&raw, path.c_str(), L"rb") != 0 || !raw) return false;
    const std::unique_ptr<FILE, FileCloser> f(raw);
    if (_fseeki64(f.get(), 0, SEEK_END) != 0) return false;
    const long long n = _ftelli64(f.get());
    if (n < 0 || _fseeki64(f.get(), 0, SEEK_SET) != 0) return false;
    out.resize(static_cast<std::size_t>(n));
    return out.empty() || std::fread(out.data(), 1, out.size(), f.get()) == out.size();
}

std::filesystem::path dump_dir(const std::string& rom_dir, const char* env, const std::filesystem::path& sub) {
    char buf[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableA(env, buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return std::filesystem::path(buf);
    return std::filesystem::path(rom_dir).parent_path() / sub;
}

bool require_dump(const std::filesystem::path& path, const std::string& what) {
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) return true;
    skip(what + " fehlt: " + path.string());
    return false;
}

}  // namespace evermore::test

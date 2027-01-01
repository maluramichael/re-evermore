#include "support.h"

#include "os_compat.h"

#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>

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
    // NOLINTNEXTLINE(clang-analyzer-unix.Stream): the deleter closes it, the analyzer does not see that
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

std::filesystem::path intro_trace_dir(const std::string& rom_dir) {
    return dump_dir(rom_dir, "EVERMORE_INTRO_TRACE", std::filesystem::path("intro") / "trace2");
}

bool require_dump(const std::filesystem::path& path, const std::string& what) {
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) return true;
    skip(what + " fehlt: " + path.string());
    return false;
}

bool read_line(std::istream& in, std::string& line) {
    if (!std::getline(in, line)) return false;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return true;
}

std::vector<SoundCommand> load_port_commands(const std::filesystem::path& path, int from, int end) {
    std::vector<SoundCommand> out;
    std::ifstream in(path);
    std::uint8_t port[4] = {};
    for (std::string line; evermore::test::read_line(in, line);) {
        int f = 0, p = 0;
        unsigned v = 0;
        if (std::sscanf(line.c_str(), "frame=%d port=%d value=%u", &f, &p, &v) != 3 || p < 0 || p > 3) continue;
        port[p] = static_cast<std::uint8_t>(v);
        if (p != 3 || f < from || f >= end) continue;
        if (v == 0x0E || v == 0x02 || v == 0x06) continue;  // song: upload, then $02 and start
        out.push_back({f, port[3], port[0], port[1]});
    }
    return out;
}

PassClock PassClock::from_passes(const std::filesystem::path& path) {
    PassClock c;
    std::ifstream in(path);
    for (std::string line; evermore::test::read_line(in, line);) {
        std::istringstream s(line);
        int f = 0;
        std::string tick;
        if (s >> f >> tick) c.add(f, static_cast<std::uint32_t>(std::stoul(tick, nullptr, 16)));
    }
    constexpr std::string_view kOpMusic = "33";  // script command $33 MUSIC
    std::ifstream ops(path.parent_path() / "ops.txt");
    std::uint32_t loading_tick = 0;
    int loading_frame = -1;  // MUSIC after which no command in a later frame has come yet
    for (std::string line; evermore::test::read_line(ops, line);) {
        std::istringstream s(line);
        int f = 0;
        std::string tick, pc, op;
        if (!(s >> f >> tick >> pc >> op)) continue;
        // ops.txt names only the lower word of the tick ($0B19); the opening stays below it.
        const auto t = static_cast<std::uint32_t>(std::stoul(tick, nullptr, 16));
        if (loading_frame >= 0 && t == loading_tick && f > loading_frame) {
            c.add_song_load(t, loading_frame, f);
            loading_frame = -1;
        }
        if (op != kOpMusic) continue;
        c.add_song_load(t, f);
        loading_tick = t;
        loading_frame = f;
    }
    return c;
}

std::map<int, NmiLine> load_nmi(const std::filesystem::path& path) {
    std::map<int, NmiLine> out;
    std::ifstream in(path);
    for (std::string line; evermore::test::read_line(in, line);) {
        std::istringstream s(line);
        int f = 0, done = 0, pending = 0;
        std::uint32_t tick = 0;
        if (!(s >> f >> done >> tick)) continue;
        s >> pending;  // older dumps without the column: 0
        out[f] = {f, done != 0, tick, pending};
    }
    return out;
}

}  // namespace evermore::test

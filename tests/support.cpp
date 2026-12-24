#include "support.h"

#include "os_compat.h"

#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>

#include "check.h"
#include "re/filesystem.h"
#include "re/string_view.h"
#include "rom/rom_check.h"

namespace evermore {
namespace test {
namespace {

struct FileCloser {
    void operator()(FILE* f) const { std::fclose(f); }
};

}  // namespace

re::fs::path rom_file(const std::string& rom_dir, const std::string& name) {
    return re::fs::path(rom_dir) / name;
}

std::vector<std::uint8_t> load_europe_rom(const std::string& rom_dir) {
    std::vector<std::uint8_t> rom;
    load_rom(rom_file(rom_dir).wstring(), rom);
    return rom;
}

bool read_file(const re::fs::path& path, std::vector<std::uint8_t>& out) {
    out.clear();
    FILE* raw = nullptr;
    if (_wfopen_s(&raw, path.c_str(), L"rb") != 0 || !raw) return false;
    // NOLINTNEXTLINE(clang-analyzer-unix.Stream): FileCloser closes it, the check does not see it on the Mac.
    const std::unique_ptr<FILE, FileCloser> f(raw);
    if (_fseeki64(f.get(), 0, SEEK_END) != 0) return false;
    const long long n = _ftelli64(f.get());
    if (n < 0 || _fseeki64(f.get(), 0, SEEK_SET) != 0) return false;
    out.resize(static_cast<std::size_t>(n));
    return out.empty() || std::fread(out.data(), 1, out.size(), f.get()) == out.size();
}

re::fs::path dump_dir(const std::string& rom_dir, const char* env, const re::fs::path& sub) {
    char buf[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableA(env, buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return re::fs::path(buf);
    return re::fs::path(rom_dir).parent_path() / sub;
}

re::fs::path intro_trace_dir(const std::string& rom_dir) {
    return dump_dir(rom_dir, "EVERMORE_INTRO_TRACE", re::fs::path("intro") / "trace2");
}

bool require_dump(const re::fs::path& path, const std::string& what) {
    std::error_code ec;
    if (re::fs::exists(path, ec)) return true;
    skip(what + " fehlt: " + path.string());
    return false;
}

std::vector<SoundCommand> load_port_commands(const re::fs::path& path, int from, int end) {
    std::vector<SoundCommand> out;
    std::ifstream in(path);
    std::uint8_t port[4] = {};
    for (std::string line; std::getline(in, line);) {
        int f = 0, p = 0;
        unsigned v = 0;
        if (std::sscanf(line.c_str(), "frame=%d port=%d value=%u", &f, &p, &v) != 3 || p < 0 || p > 3) continue;
        port[p] = static_cast<std::uint8_t>(v);
        if (p != 3 || f < from || f >= end) continue;
        if (v == 0x0E || v == 0x02 || v == 0x06) continue;  // Lied: Hochladen, danach $02 und Start
        out.push_back({f, port[3], port[0], port[1]});
    }
    return out;
}

PassClock PassClock::from_passes(const re::fs::path& path) {
    PassClock c;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        int f = 0;
        std::string tick;
        if (s >> f >> tick) c.add(f, static_cast<std::uint32_t>(std::stoul(tick, nullptr, 16)));
    }
    constexpr re::string_view kOpMusic = "33";  // Skriptbefehl $33 MUSIC
    std::ifstream ops(path.parent_path() / "ops.txt");
    std::uint32_t loading_tick = 0;
    int loading_frame = -1;  // MUSIC, nach dem noch kein Befehl in einem späteren Bild kam
    for (std::string line; std::getline(ops, line);) {
        std::istringstream s(line);
        int f = 0;
        std::string tick, pc, op;
        if (!(s >> f >> tick >> pc >> op)) continue;
        // ops.txt nennt nur das untere Wort des Takts ($0B19); der Vorspann bleibt darunter.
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

std::map<int, NmiLine> load_nmi(const re::fs::path& path) {
    std::map<int, NmiLine> out;
    std::ifstream in(path);
    for (std::string line; std::getline(in, line);) {
        std::istringstream s(line);
        int f = 0, done = 0, pending = 0;
        std::uint32_t tick = 0;
        if (!(s >> f >> done >> tick)) continue;
        s >> pending;  // ältere Abzüge ohne die Spalte: 0
        out[f] = {f, done != 0, tick, pending};
    }
    return out;
}

}  // namespace test
}  // namespace evermore

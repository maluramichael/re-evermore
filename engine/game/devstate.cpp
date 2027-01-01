#include "game/devstate.h"

#ifdef _WIN32
#include <windows.h>

#include <shlobj.h>
#endif

#include <charconv>
#include <fstream>
#include <ostream>
#include <string_view>
#include <system_error>
#include <utility>

#include "debug/debug_keys.h"  // kDevSlots
#include "platform/win32_util.h"
#include "re/file.h"
#include "rom/rom_check.h"

namespace evermore::game {
namespace {

constexpr std::string_view kMagicPrefix = "re-evermore devstate ";
// Header lines between signature and inputs: start, rom and five details, more is broken.
constexpr int kMaxHeaderLines = 10;
// Longest line allowed in the header (scene, start, time) and among the runs ("2000000 ffff").
constexpr std::size_t kMaxHeaderLineChars = 512;
constexpr std::size_t kMaxRunLineChars = 32;
// The header is in the first 4 KiB (it only gets that long with absurd scene or start names; then it counts as
// unreadable at program start, loading reads the whole file).
constexpr std::size_t kHeaderBytes = 4096;
// Largest slot file: header plus kMaxDevStateInputs runs of at most 13 characters ("2000000 ffff\n"), rounded up.
constexpr std::uintmax_t kMaxFileBytes = 32u << 20;

std::filesystem::path local_appdata() {
#ifdef _WIN32
    std::wstring v = environment_variable(L"LOCALAPPDATA");
    if (v.empty()) {
        // Windows XP does not know the variable: ask the shell for the folder.
        wchar_t buf[MAX_PATH] = {};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, buf))) v = buf;
    }
#else
    const std::wstring v = user_data_dir();
#endif
    return v.empty() ? std::filesystem::temp_directory_path() : std::filesystem::path(v);
}

void write_runs(std::ostream& out, const std::vector<std::uint16_t>& inputs) {
    for (std::size_t i = 0; i < inputs.size();) {
        std::size_t run = 1;
        while (i + run < inputs.size() && inputs[i + run] == inputs[i]) ++run;
        out << std::dec << run << ' ' << std::hex << inputs[i] << '\n';
        i += run;
    }
}

bool holds_slots(const std::filesystem::path& dir) {
    std::error_code ec;
    for (int slot = 1; slot <= debug::kDevSlots; ++slot)
        if (std::filesystem::exists(devstate_file(dir, slot), ec)) return true;
    return false;
}

// Creating a file is the only answer that counts: rights, a read-only medium and Program Files all show up there.
bool takes_files(const std::filesystem::path& dir) {
    if (dir.empty()) return false;
    const std::filesystem::path probe = dir / "slots.probe";
    if (!std::ofstream(probe, std::ios::binary)) return false;
    std::error_code ec;
    std::filesystem::remove(probe, ec);
    return true;
}

// At most max bytes from the start of the file; with whole the whole file must fit.
bool read_bytes(const std::filesystem::path& file, std::size_t max, bool whole, std::string& out) {
    const std::uint64_t size = re::file_size(file.u8string());  // 0 if missing
    if (whole && size > max) return false;
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    out.resize(static_cast<std::size_t>(size < max ? size : max));
    in.read(out.data(), static_cast<std::streamsize>(out.size()));
    return in.gcount() == static_cast<std::streamsize>(out.size());
}

// Next line without '\n'; false at the end or if the line is longer than max_chars.
bool next_line(std::string_view& rest, std::string_view& line, std::size_t max_chars) {
    if (rest.empty()) return false;
    const std::size_t end = rest.find('\n');
    const std::size_t len = end == std::string_view::npos ? rest.size() : end;
    if (len > max_chars) return false;
    line = rest.substr(0, len);
    rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
    return true;
}

// Number that consumes the whole text (no sign for unsigned, no overflow).
template <class T>
bool parse_number(std::string_view s, T& v, int base = 10) {
    T out{};
    const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out, base);
    if (s.empty() || ec != std::errc() || p != s.data() + s.size()) return false;
    v = out;
    return true;
}

// A detail from version 2 on; false for an unknown key or a wrong number.
bool apply_meta(std::string_view key, std::string_view value, DevState& s) {
    DevStateMeta& m = s.meta;
    if (key == "rom" && s.version >= 3) {
        s.rom = value;
        return true;
    }
    if (key == "scene" || key == "saved") {
        (key == "scene" ? m.scene : m.saved) = value;
        return true;
    }
    if (key == "map") {
        int map = -1;
        if (!parse_number(value, map)) return false;
        m.map = map;
        return true;
    }
    if (key == "frame") return parse_number(value, m.frame);
    if (key == "hz") return parse_number(value, m.logic_hz);
    return false;
}

// Signature of the version (1 to kDevStateVersion), 0 if none.
int parse_magic(std::string_view line) {
    int v = 0;
    if (line.substr(0, kMagicPrefix.size()) != kMagicPrefix) return 0;
    if (!parse_number(line.substr(kMagicPrefix.size()), v) || v < 1 || v > kDevStateVersion) return 0;
    return v;
}

// Signature and header up to and including the inputs line; rest then points at the runs.
bool read_header(std::string_view& rest, DevState& out) {
    std::string_view line;
    DevState s;
    if (!next_line(rest, line, kMaxHeaderLineChars)) return false;
    s.version = parse_magic(line);
    if (s.version == 0) return false;
    if (s.version < 3) s.rom = kEuropeRomSha1;
    bool have_start = false;
    for (int n = 0; n < kMaxHeaderLines && next_line(rest, line, kMaxHeaderLineChars); ++n) {
        const std::size_t sp = line.find(' ');
        const std::string_view key = line.substr(0, sp);
        const std::string_view value = sp == std::string_view::npos ? std::string_view() : line.substr(sp + 1);
        if (key == "inputs") {
            if (!have_start || !parse_number(value, s.ticks) || s.ticks > kMaxDevStateInputs) return false;
            out = std::move(s);
            return true;
        }
        if (key == "start") {
            s.start = value;
            have_start = true;
        } else if (s.version < 2 || !apply_meta(key, value, s)) {
            return false;
        }
    }
    return false;
}

// One run "<count> <bits hex>"; together at most ticks inputs. Bounded: every valid line brings at least one
// input, so at most ticks lines (lines counts them).
bool read_run(std::string_view& rest, std::size_t ticks, std::size_t& lines, std::vector<std::uint16_t>& out) {
    std::string_view line;
    if (lines >= ticks || !next_line(rest, line, kMaxRunLineChars)) return false;
    ++lines;
    const std::size_t sp = line.find(' ');
    std::size_t run = 0;
    unsigned bits = 0;
    if (sp == std::string_view::npos || !parse_number(line.substr(0, sp), run) ||
        !parse_number(line.substr(sp + 1), bits, 16) || run == 0 || run > ticks - out.size() || bits > 0xFFFF)
        return false;
    out.insert(out.end(), run, static_cast<std::uint16_t>(bits));
    return true;
}

}  // namespace

std::filesystem::path player_slot_dir(const std::filesystem::path& exe_dir, const std::filesystem::path& user_dir) {
    if (holds_slots(user_dir) || !takes_files(exe_dir)) return user_dir;
    return exe_dir / "slots";
}

std::filesystem::path devstate_dir(const std::filesystem::path& exe_dir) {
    std::error_code ec;
    for (std::filesystem::path p = exe_dir; !p.empty(); p = p.parent_path()) {
        // Only a work tree of the repo (.git is a folder in the main tree, a file in worktrees): the user profile often
        // has its own .local (e.g. ~/.local/bin of uv), the slots do not belong there.
        if (std::filesystem::is_directory(p / ".local", ec) && std::filesystem::exists(p / ".git", ec))
            return p / ".local" / "devstates";
        if (p == p.parent_path()) break;
    }
    return player_slot_dir(exe_dir, local_appdata() / "re-evermore" / "devstates");
}

std::filesystem::path devstate_file(const std::filesystem::path& dir, int slot) {
    return dir / ("slot" + std::to_string(slot) + ".txt");
}

std::filesystem::path devstate_preview_file(const std::filesystem::path& dir, int slot) {
    return dir / ("slot" + std::to_string(slot) + ".bmp");
}

bool save_devstate(const std::filesystem::path& file, const DevState& s) {
    if (s.inputs.size() > kMaxDevStateInputs) return false;  // could not be loaded again
    // First completely into a neighbor file, then rename: an abort leaves the old slot in place.
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::filesystem::path temp = file;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        const DevStateMeta& m = s.meta;
        out << kMagicPrefix << kDevStateVersion << "\nstart " << s.start << "\nrom " << s.rom << "\nscene " << m.scene
            << "\nmap " << m.map.value_or(-1) << "\nframe " << m.frame << "\nhz " << m.logic_hz << "\nsaved " << m.saved
            << "\ninputs " << s.inputs.size() << "\n";
        write_runs(out, s.inputs);
        out.close();
        if (!out) {
            std::filesystem::remove(temp, ec);
            return false;
        }
    }
    std::filesystem::rename(temp, file, ec);  // replaces an existing file (MoveFileExW)
    if (!ec) return true;
    std::filesystem::remove(temp, ec);
    return false;
}

bool load_devstate_header(const std::filesystem::path& file, DevState& out) {
    std::string bytes;
    if (!read_bytes(file, kHeaderBytes, false, bytes)) return false;
    std::string_view rest = bytes;
    return read_header(rest, out);
}

bool DevStateReader::open(const std::filesystem::path& file) {
    status_ = Status::Broken;
    state_ = DevState();
    lines_ = 0;
    if (!read_bytes(file, static_cast<std::size_t>(kMaxFileBytes), true, bytes_)) return false;
    rest_ = bytes_;
    if (!read_header(rest_, state_)) return false;
    state_.inputs.reserve(state_.ticks);
    body_ = rest_.size();
    status_ = Status::Reading;
    return true;
}

DevStateReader::Status DevStateReader::advance(const std::function<bool()>& stop) {
    if (status_ != Status::Reading) return status_;
    // Bounded by the bytes: every line consumes at least one.
    while (!rest_.empty()) {
        if (!read_run(rest_, state_.ticks, lines_, state_.inputs)) return status_ = Status::Broken;
        if (!rest_.empty() && stop && stop()) return status_;
    }
    status_ = state_.inputs.size() == state_.ticks ? Status::Done : Status::Broken;
    return status_;
}

int DevStateReader::percent() const {
    if (status_ == Status::Done || body_ == 0) return 100;
    return static_cast<int>((body_ - rest_.size()) * 100 / body_);
}

bool load_devstate(const std::filesystem::path& file, DevState& out) {
    DevStateReader r;
    if (!r.open(file) || r.advance(nullptr) != DevStateReader::Status::Done) return false;
    out = r.take();
    return true;
}

bool remove_devstate(const std::filesystem::path& dir, int slot) {
    // First the slot file: if it stays (open), its preview picture stays too. A missing file is not an error (remove
    // then returns false without ec).
    for (const auto& f : {devstate_file(dir, slot), devstate_preview_file(dir, slot)}) {
        std::error_code ec;
        std::filesystem::remove(f, ec);
        if (ec) return false;
    }
    return true;
}

}  // namespace evermore::game

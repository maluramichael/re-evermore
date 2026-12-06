#include "game/devstate.h"

#include <charconv>
#include <cstdio>
#include <fstream>
#include <istream>
#include <ostream>
#include <string_view>
#include <utility>

#include "platform/win32_util.h"

namespace evermore::game {
namespace {

constexpr const char* kMagicV1 = "re-evermore devstate 1";
constexpr const char* kMagicV2 = "re-evermore devstate 2";
// Kopfzeilen zwischen Kennung und inputs: start und fünf Angaben der Version 2, mehr ist kaputt.
constexpr int kMaxHeaderLines = 8;

std::filesystem::path local_appdata() {
    const std::wstring v = environment_variable(L"LOCALAPPDATA");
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

bool parse_int(std::string_view s, int& v) {
    int out = 0;
    const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
    if (ec != std::errc() || p != s.data() + s.size()) return false;
    v = out;
    return true;
}

// Eine Angabe der Version 2; false bei unbekanntem Schlüssel oder falscher Zahl.
bool apply_meta(std::string_view key, std::string_view value, DevStateMeta& m) {
    if (key == "scene") {
        m.scene = value;
        return true;
    }
    if (key == "saved") {
        m.saved = value;
        return true;
    }
    if (key == "map") return parse_int(value, m.map);
    if (key == "frame") return parse_int(value, m.frame);
    if (key == "hz") return parse_int(value, m.logic_hz);
    return false;
}

// Kennung und Kopf bis einschließlich der Zeile inputs.
bool read_header(std::istream& in, DevState& out) {
    std::string line;
    if (!std::getline(in, line)) return false;
    DevState s;
    if (line == kMagicV1)
        s.version = 1;
    else if (line != kMagicV2)
        return false;
    bool have_start = false;
    for (int n = 0; n < kMaxHeaderLines && std::getline(in, line); ++n) {
        if (line.rfind("inputs ", 0) == 0) {
            std::size_t total = 0;
            if (!have_start || std::sscanf(line.c_str(), "inputs %zu", &total) != 1 || total > kMaxDevStateInputs)
                return false;
            s.ticks = total;
            out = std::move(s);
            return true;
        }
        const std::size_t sp = line.find(' ');
        const std::string_view key = std::string_view(line).substr(0, sp);
        const std::string_view value =
            sp == std::string::npos ? std::string_view() : std::string_view(line).substr(sp + 1);
        if (key == "start") {
            s.start = value;
            have_start = true;
        } else if (s.version < 2 || !apply_meta(key, value, s.meta)) {
            return false;
        }
    }
    return false;
}

}  // namespace

std::filesystem::path devstate_dir(const std::filesystem::path& exe_dir) {
    std::error_code ec;
    for (std::filesystem::path p = exe_dir; !p.empty(); p = p.parent_path()) {
        // Nur ein Arbeitsbaum des Repos (.git ist im Hauptbaum ein Ordner, in Worktrees eine Datei): das
        // Benutzerprofil hat oft selbst ein .local (z. B. ~/.local/bin von uv), dort gehören die Plätze nicht hin.
        if (std::filesystem::is_directory(p / ".local", ec) && std::filesystem::exists(p / ".git", ec))
            return p / ".local" / "devstates";
        if (p == p.parent_path()) break;
    }
    return local_appdata() / "re-evermore" / "devstates";
}

std::filesystem::path devstate_file(const std::filesystem::path& dir, int slot) {
    return dir / ("slot" + std::to_string(slot) + ".txt");
}

std::filesystem::path devstate_preview_file(const std::filesystem::path& dir, int slot) {
    return dir / ("slot" + std::to_string(slot) + ".bmp");
}

bool save_devstate(const std::filesystem::path& file, const DevState& s) {
    // Erst vollständig in eine Nachbardatei, dann umbenennen: ein Abbruch lässt den alten Platz stehen.
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::filesystem::path temp = file;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        const DevStateMeta& m = s.meta;
        out << kMagicV2 << "\nstart " << s.start << "\nscene " << m.scene << "\nmap " << m.map << "\nframe " << m.frame
            << "\nhz " << m.logic_hz << "\nsaved " << m.saved << "\ninputs " << s.inputs.size() << "\n";
        write_runs(out, s.inputs);
        out.close();
        if (!out) {
            std::filesystem::remove(temp, ec);
            return false;
        }
    }
    std::filesystem::rename(temp, file, ec);  // ersetzt eine vorhandene Datei (MoveFileExW)
    if (ec) std::filesystem::remove(temp, ec);
    return !ec;
}

bool load_devstate_header(const std::filesystem::path& file, DevState& out) {
    std::ifstream in(file, std::ios::binary);
    return in && read_header(in, out);
}

bool load_devstate(const std::filesystem::path& file, DevState& out) {
    std::ifstream in(file, std::ios::binary);
    DevState s;
    if (!in || !read_header(in, s)) return false;
    std::vector<std::uint16_t> read;
    read.reserve(s.ticks);
    std::size_t run = 0;
    unsigned bits = 0;
    while (in >> std::dec >> run >> std::hex >> bits) {
        if (run > s.ticks - read.size() || bits > 0xFFFF) return false;
        read.insert(read.end(), run, static_cast<std::uint16_t>(bits));
    }
    if (read.size() != s.ticks || !in.eof()) return false;
    s.inputs = std::move(read);
    out = std::move(s);
    return true;
}

bool remove_devstate(const std::filesystem::path& dir, int slot) {
    bool ok = true;
    for (const auto& f : {devstate_file(dir, slot), devstate_preview_file(dir, slot)}) {
        std::error_code ec;
        std::filesystem::remove(f, ec);  // fehlt die Datei, ist das kein Fehler (remove gibt dann false)
        ok = ok && !ec;
    }
    return ok;
}

}  // namespace evermore::game

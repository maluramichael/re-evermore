#include "game/devstate.h"

#include <cstdio>
#include <fstream>
#include <ostream>
#include <utility>

#include "platform/win32_util.h"

namespace evermore::game {
namespace {

constexpr const char* kMagic = "re-evermore devstate 1";
// Obergrenze beim Lesen: knapp sechs Stunden Spiel mit 50 Hz, schützt vor kaputten Zahlen.
constexpr std::size_t kMaxInputs = 1u << 20;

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

bool save_devstate(const std::filesystem::path& file, const std::string& start,
                   const std::vector<std::uint16_t>& inputs) {
    // Erst vollständig in eine Nachbardatei, dann umbenennen: ein Abbruch lässt den alten Platz stehen.
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::filesystem::path temp = file;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << kMagic << "\nstart " << start << "\ninputs " << inputs.size() << "\n";
        write_runs(out, inputs);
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

bool load_devstate(const std::filesystem::path& file, std::string& start, std::vector<std::uint16_t>& inputs) {
    std::ifstream in(file, std::ios::binary);
    std::string line;
    if (!in || !std::getline(in, line) || line != kMagic) return false;
    if (!std::getline(in, line) || line.rfind("start ", 0) != 0) return false;
    const std::string read_start = line.substr(6);
    std::size_t total = 0;
    if (!std::getline(in, line) || std::sscanf(line.c_str(), "inputs %zu", &total) != 1 || total > kMaxInputs)
        return false;
    std::vector<std::uint16_t> read;
    read.reserve(total);
    std::size_t run = 0;
    unsigned bits = 0;
    while (in >> std::dec >> run >> std::hex >> bits) {
        if (run > total - read.size() || bits > 0xFFFF) return false;
        read.insert(read.end(), run, static_cast<std::uint16_t>(bits));
    }
    if (read.size() != total || !in.eof()) return false;
    start = read_start;
    inputs = std::move(read);
    return true;
}

}  // namespace evermore::game

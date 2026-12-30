#include "program_run.h"

#include <fstream>
#include <sstream>

#include "check.h"
#include "re/launcher/system.h"
#include "support.h"

namespace evermore::test {
namespace {

#ifdef _WIN32
constexpr const char* kGame = "evermore.exe";
#else
constexpr const char* kGame = "evermore";
#endif

}  // namespace

std::filesystem::path fresh_folder(const std::string& utf8_name) {
    const std::filesystem::path folder = std::filesystem::path(exe_dir()) / std::filesystem::u8path(utf8_name);
    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
    std::filesystem::create_directories(folder, ec);
    check(!ec, "folder made: " + folder.u8string() + (ec ? ", " + ec.message() : ""));
    return folder;
}

void install_game(const std::filesystem::path& folder) {
    std::error_code ec;
    std::filesystem::copy_file(std::filesystem::path(exe_dir()) / kGame, folder / kGame, ec);
    check(!ec, "the game copied to " + folder.u8string() + (ec ? ", " + ec.message() : ""));
}

std::vector<std::uint8_t> made_up_rom(std::size_t size) {
    std::vector<std::uint8_t> data(size);
    for (std::size_t i = 0; i < size; ++i) data[i] = static_cast<std::uint8_t>(i * 7);
    return data;
}

void write_made_up_rom(const std::filesystem::path& file) {
    const std::vector<std::uint8_t> data = made_up_rom(4096);
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    check(static_cast<bool>(out), "written: " + file.u8string());
}

GameRun run_game(const std::filesystem::path& folder, const std::vector<std::string>& args) {
    re::launcher::Run start;
    start.exe = (folder / kGame).u8string();
    start.args = args;
    // -quit: a ROM that is not there opens an empty window, which would wait for ever (it implies -background).
    start.args.insert(start.args.begin(), {"-quit", "5"});
    start.capture = true;
    start.timeout_ms = 90000;  // a guard against a hang, not a measure of speed
    const re::launcher::RunResult result = re::launcher::run(start);

    GameRun run;
    run.exit_code = result.exit_code;
    if (!result.started || result.timed_out) run.error = result.timed_out ? "timed out" : result.error;
    std::vector<std::uint8_t> bytes;
    read_file(folder / "evermore.log", bytes);
    run.log.assign(bytes.begin(), bytes.end());
    std::istringstream text(run.log);
    for (std::string line; read_line(text, line);) run.lines.push_back(line);
    return run;
}

}  // namespace evermore::test

// re-evermore-launcher and the game as built programs beside the test, outside Windows (there: tests/test_app.cpp).
// Always in the background mode, without a visible window.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include "check.h"
#include "re/launcher/system.h"
#include "support.h"

using namespace re::launcher;
using evermore::test::check;

namespace {

constexpr int kOk = 0, kNoRom = 3;  // exit codes of the launcher (launcher/main.cpp)
constexpr const char* kLauncher = "re-evermore-launcher";

std::filesystem::path built(const char* program) {
    return std::filesystem::path(evermore::test::exe_dir()) / program;
}

// A folder of its own for one case, empty and gone at its end.
struct Folder {
    std::filesystem::path path;

    explicit Folder(const char* name) : path(std::filesystem::path(evermore::test::exe_dir()) / name) {
        std::filesystem::remove_all(path);
        std::filesystem::create_directories(path);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
    Folder(Folder&&) = delete;
    Folder& operator=(Folder&&) = delete;
    ~Folder() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

// Copies of the launcher and the game, so that the ini files and the log of a case are its own.
std::filesystem::path installed(const Folder& folder) {
    for (const char* program : {kLauncher, "evermore"})
        std::filesystem::copy_file(built(program), folder.path / program);
    return folder.path / kLauncher;
}

// Its exit code, -1 if it did not start or hung.
int run_launcher(const std::filesystem::path& launcher, std::vector<std::string> args) {
    args.insert(args.begin(), "-background");
    Run start;
    start.exe = launcher.string();
    start.args = args;
    start.capture = true;
    start.timeout_ms = 90000;  // a guard against a hang, not a measure of speed
    const RunResult result = run(start);
    std::string line;
    for (const std::string& arg : args) line += " " + arg;
    std::printf("     %s%s: exit %d %s%s\n", kLauncher, line.c_str(), result.exit_code, result.error.c_str(),
                result.output.c_str());
    return result.started && !result.timed_out ? result.exit_code : -1;
}

}  // namespace

EVERMORE_TEST(launcher_program_draws_itself_and_quits) {
    const Folder folder("launcher-program");
    const std::filesystem::path launcher = installed(folder);
    const std::filesystem::path picture = folder.path / "window.png";
    check(run_launcher(launcher, {"-tab", "picture", "-shot", picture.string()}) == kOk, "the launcher ends well");
    std::error_code ec;
    check(std::filesystem::file_size(picture, ec) > 20000 && !ec, "a picture of the window");
    check(run_launcher(launcher, {"-play"}) == kNoRom, "Play without a ROM is refused");
}

// The ROM beside the program is found, and what is chosen reaches the game: -room and -shot draw that map and end.
EVERMORE_TEST_DATA(launcher_program_plays_the_rom_beside_it) {
    const Folder folder("launcher-program-play");
    const std::filesystem::path launcher = installed(folder);
    const std::filesystem::path rom = evermore::test::rom_file(rom_dir);
    std::filesystem::copy_file(rom, folder.path / rom.filename());
    const std::filesystem::path map = folder.path / "map.bmp";
    check(run_launcher(launcher, {"-play", "-set", "-room=16", "-set", "-shot=" + map.string()}) == kOk,
          "Play starts the game");
    std::error_code ec;
    check(std::filesystem::file_size(map, ec) > 100000 && !ec, "the game drew the chosen map");
}

// Reports of players (re-playbook handbook 57): a report about one game of the family counts for all of them, so each
// kind has a fixed case name starting with report_. None of them needs the game's data. tools/family.txt names the
// kinds that cannot happen here.
#include "os_compat.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "re/launcher/system.h"
#include "rom/rom_check.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;

namespace {

#ifdef _WIN32
constexpr const char* kEngine = "evermore.exe";
#else
constexpr const char* kEngine = "evermore";
#endif
constexpr int kUnknownRom = 2;  // exit code of the engine (app/main.cpp)

std::vector<std::uint8_t> made_up_rom(std::size_t size) {
    std::vector<std::uint8_t> data(size);
    for (std::size_t i = 0; i < size; ++i) data[i] = static_cast<std::uint8_t>(i * 7);
    return data;
}

bool has(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

std::size_t count(const std::string& text, const std::string& part) {
    std::size_t n = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) ++n;
    return n;
}

}  // namespace

EVERMORE_TEST(report_other_edition) {
    const std::vector<std::uint8_t> data = made_up_rom(2048);
    const RomCheck unknown = check_rom_bytes(data.data(), data.size());
    RomCheck other;
    other.status = RomStatus::Unsupported;
    other.name = "Secret of Evermore (USA)";
    RomCheck missing;

    for (const RomCheck& c : {unknown, other, missing}) {
        const std::string message = rom_refusal(c, "games/my rom.sfc");
        check(has(message, "games/my rom.sfc"), "names the file: " + message);
        check(has(message, "Secret of Evermore (Europe)"), "says which version works: " + message);
        check(has(message, "-rom"), "says what to do: " + message);
    }
    check(has(rom_refusal(unknown, "a.sfc"), unknown.sha1), "an unknown file is named by its SHA1 too");
    check(has(rom_refusal(other, "a.sfc"), other.name), "a known version is named");

    // A copier header (size % 1024 == 512) is left out of the hash, as before.
    std::vector<std::uint8_t> headed(512, 0xEE);
    headed.insert(headed.end(), data.begin(), data.end());
    const RomCheck with_header = check_rom_bytes(headed.data(), headed.size());
    check(with_header.copier_header && with_header.sha1 == unknown.sha1, "copier header ignored");
}

// The built program with a file that is no ROM: one message with its name, then a clean end.
EVERMORE_TEST(report_other_edition_start_ends_cleanly) {
    namespace fs = std::filesystem;
    const fs::path folder = fs::path(evermore::test::exe_dir()) / "report-other-edition";
    fs::remove_all(folder);
    fs::create_directories(folder);
    fs::copy_file(fs::path(evermore::test::exe_dir()) / kEngine, folder / kEngine);
    const std::vector<std::uint8_t> data = made_up_rom(4096);
    std::ofstream(folder / "no-evermore.sfc", std::ios::binary)
        .write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));

    re::launcher::Run start;
    start.exe = (folder / kEngine).string();
    start.args = {"-background", "-rom", (folder / "no-evermore.sfc").string(), "-check"};
    start.capture = true;
    start.timeout_ms = 90000;  // a guard against a hang, not a measure of speed
    const re::launcher::RunResult result = re::launcher::run(start);
    check(result.started && !result.timed_out && result.exit_code == kUnknownRom,
          "ends with exit code 2, is " + std::to_string(result.exit_code) + " " + result.error);
    std::vector<std::uint8_t> log;
    evermore::test::read_file(folder / "evermore.log", log);
    const std::string text(log.begin(), log.end());
    // The message of the dialog is the log line that says what the engine needs.
    check(count(text, "re-evermore needs") == 1, "one message: " + text);
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
        if (has(line, "re-evermore needs"))
            check(has(line, "no-evermore.sfc"), "the message names the file: " + line);
    std::error_code ec;
    fs::remove_all(folder, ec);
}

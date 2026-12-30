#pragma once
// The built game in a folder of its own, as a player has it, and the log it leaves there (tests/test_reports.cpp,
// tests/test_launcher.cpp).
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace evermore::test {

constexpr int kUnknownRomExit = 2;  // exit code of the engine (app/main.cpp)

// An empty folder below the test program's own, named by this UTF-8 text.
std::filesystem::path fresh_folder(const std::string& utf8_name);
// Copies the built game program into folder.
void install_game(const std::filesystem::path& folder);

// Bytes that are no ROM, the same for a size every time.
std::vector<std::uint8_t> made_up_rom(std::size_t size);
void write_made_up_rom(const std::filesystem::path& file);

struct GameRun {
    int exit_code = -1;
    std::string error;               // why it did not run or end, else empty
    std::string log;                 // evermore.log beside the program
    std::vector<std::string> lines;  // the same, one by one without line ends
};

// Runs the game installed in folder, unseen, with these arguments (UTF-8).
GameRun run_game(const std::filesystem::path& folder, const std::vector<std::string>& args);

}  // namespace evermore::test

// Reports of players (re-playbook handbook 57): a report about one game of the family counts for all of them, so each
// kind has a fixed case name starting with report_. None of them needs the game's data. tools/family.txt names the
// kinds that cannot happen here. report_no_original_content is in tests/test_setup.cpp.
#include "os_compat.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "core/sha1.h"
#include "core/utf8.h"
#include "game/clock.h"
#include "game/devstate.h"
#include "gfx/ppu.h"
#include "gfx/wide_layout.h"
#include "platform/display.h"
#include "platform/settings_file.h"
#include "program_run.h"
#include "re/launcher/system.h"
#include "re/user_dir.h"
#include "rom/rom_check.h"
#include "save/sram.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::fresh_folder;
using evermore::test::GameRun;
using evermore::test::install_game;
using evermore::test::made_up_rom;
using evermore::test::run_game;
using evermore::test::write_made_up_rom;

namespace {

#ifdef _WIN32
constexpr const char* kEngine = "evermore.exe";
#else
constexpr const char* kEngine = "evermore";
#endif
constexpr bool kNoCrop = false;  // the game's window never crops (WindowOptions::allow_crop)

bool has(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

std::size_t count(const std::string& text, const std::string& part) {
    std::size_t n = 0;
    for (std::size_t at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size())) ++n;
    return n;
}

}  // namespace

EVERMORE_TEST(report_folder_names_no_write_rights) {
    const std::string program = "program folder";
    const std::string user = re::user_dir("re-evermore");
    for (const auto& choice : {std::pair<bool, std::string>{false, user}, {true, program}}) {
        const std::string selected = re::choose_data_dir(program, user, choice.first);
        check(selected == choice.second, choice.first ? "writable program folder stays in place"
                                                      : "read-only program folder uses the user folder");
        for (const char* name : {"evermore.ini", "launcher.ini", "evermore.srm", "evermore.log"})
            check((std::filesystem::u8path(selected) / name).parent_path() == std::filesystem::u8path(selected),
                  std::string(name) + " follows the selected data folder");
    }
}

EVERMORE_TEST(report_other_edition) {
    const std::vector<std::uint8_t> data = made_up_rom(2048);
    const RomCheck unknown = check_rom_bytes(data.data(), data.size());
    RomCheck other;
    other.status = RomStatus::Unsupported;
    other.name = "Secret of Evermore (USA)";
    const RomCheck missing;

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

// The built program with a file that is no ROM: one message with its name, then a clean end. It runs where it is built,
// beside the test, so it finds what it needs there; its log is written beside it.
EVERMORE_TEST(report_other_edition_start_ends_cleanly) {
    const std::filesystem::path bin = evermore::test::exe_dir();
    const std::filesystem::path rom = bin / "report-no-evermore.sfc";
    const std::vector<std::uint8_t> data = made_up_rom(4096);
    std::ofstream(rom, std::ios::binary)
        .write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));

    re::launcher::Run start;
    start.exe = (bin / kEngine).u8string();
    start.args = {"-background", "-rom", rom.u8string(), "-check"};
    start.capture = true;
    start.timeout_ms = 90000;  // a guard against a hang, not a measure of speed
    const re::launcher::RunResult result = re::launcher::run(start);
    check(result.started && !result.timed_out && result.exit_code == evermore::test::kUnknownRomExit,
          "ends with exit code 2, is " + std::to_string(result.exit_code) + " " + result.error);
    std::vector<std::uint8_t> log;
    evermore::test::read_file(bin / "evermore.log", log);
    const std::string text(log.begin(), log.end());
    // The message of the dialog is the log line that says what the engine needs.
    check(count(text, "re-evermore needs") == 1, "one message: " + text);
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
        if (has(line, "re-evermore needs"))
            check(has(line, "report-no-evermore.sfc"), "the message names the file: " + line);
    std::error_code ec;
    std::filesystem::remove(rom, ec);
}

namespace {

// The shown picture lies in the window, keeps its shape, and the mouse reaches its corners and middle.
void check_picture(int screen_w, int screen_h, int virt_w, bool integer) {
    const int virt_h = kSnesHeight;
    const float scale = display_scale(screen_w, screen_h, virt_w, virt_h, integer, kNoCrop);
    const Rect r = display_rect(screen_w, screen_h, virt_w, virt_h, scale);
    const std::string where = std::to_string(screen_w) + "x" + std::to_string(screen_h) + " picture " +
                              std::to_string(virt_w) + (integer ? " whole factor" : " any factor") + ": ";
    check(r.x >= 0 && r.y >= 0 && r.x + r.w <= screen_w && r.y + r.h <= screen_h, where + "inside the window");
    check(std::abs(static_cast<long long>(r.w) * virt_h - static_cast<long long>(r.h) * virt_w) <=
              std::max(virt_w, virt_h),
          where + "keeps its shape");
    check(r.h * 4 >= screen_h * 3, where + "uses at least three quarters of the height");
    check(std::abs((screen_w - r.w) / 2 - r.x) <= 1 && std::abs((screen_h - r.h) / 2 - r.y) <= 1, where + "centred");

    const auto maps = [&](int sx, int sy, int vx, int vy) {
        int got_x = -1, got_y = -1;
        check(to_virtual(r, virt_w, virt_h, sx, sy, got_x, got_y) && std::abs(got_x - vx) <= 1 &&
                  std::abs(got_y - vy) <= 1,
              where + "screen " + std::to_string(sx) + "," + std::to_string(sy) + " is " + std::to_string(vx) + "," +
                  std::to_string(vy) + ", got " + std::to_string(got_x) + "," + std::to_string(got_y));
    };
    const int right = r.x + r.w - 1, bottom = r.y + r.h - 1;
    maps(r.x, r.y, 0, 0);
    maps(right, r.y, virt_w - 1, 0);
    maps(r.x, bottom, 0, virt_h - 1);
    maps(right, bottom, virt_w - 1, virt_h - 1);
    maps(r.x + r.w / 2, r.y + r.h / 2, virt_w / 2, virt_h / 2);
    int x = 0, y = 0;
    check(!to_virtual(r, virt_w, virt_h, r.x - 1, r.y, x, y) && !to_virtual(r, virt_w, virt_h, r.x + r.w, r.y, x, y),
          where + "nothing beside the picture");
}

}  // namespace

EVERMORE_TEST(report_wide_screen) {
    // Two ultrawide screens, each full screen and as a maximized window (title bar and taskbar taken off).
    for (const Size screen : {Size{3440, 1440}, Size{5120, 1440}, Size{3440, 1377}, Size{5120, 1377}})
        for (const bool integer : {true, false}) {
            const int wide = wide_picture_width(screen.w, screen.h, integer, kNoCrop);
            // These screens are wider than 16:9, so the widescreen picture is too.
            check(wide > kWide16By9, "widescreen picture " + std::to_string(wide));
            for (const int virt_w : {kSnesWidth, kWide16By9, wide}) check_picture(screen.w, screen.h, virt_w, integer);
        }
}

namespace {

// Logic steps of ten seconds at 60 Hz, asked once a millisecond, when the counter starts at this uptime.
int steps_in_ten_seconds(long long uptime_ms, long long per_second) {
    const long long per_ms = per_second / 1000;
    long long counter = uptime_ms * per_ms;
    game::FrameClock clock(game::kDefaultLogicHz, {[&counter] { return counter; }, per_second});
    int steps = 0;
    for (int ms = 0; ms < 10000; ++ms) {
        counter += per_ms;
        steps += clock.due();
        const double wait = clock.ms_to_next();
        if (wait < 0 || wait > 17) return -1;
    }
    return steps;
}

}  // namespace

EVERMORE_TEST(report_long_uptime) {
    constexpr long long kDayMs = 24LL * 60 * 60 * 1000;
    constexpr long long kWrapMs = 1LL << 32;  // 49.7 days: a 32 bit millisecond counter starts over here
    // QueryPerformanceCounter is usually 10 MHz, std::chrono::steady_clock counts nanoseconds.
    for (const long long per_second : {10'000'000LL, 1'000'000'000LL})
        for (const long long uptime : {0LL, 28 * kDayMs, kWrapMs - 5000, 400 * kDayMs}) {
            const int steps = steps_in_ten_seconds(uptime, per_second);
            check(steps == 600, "uptime " + std::to_string(uptime) + " ms, " + std::to_string(per_second) +
                                    " per second: " + std::to_string(steps) + " steps");
        }
}

namespace {

// The start was refused and the log names this ROM.
void check_refused(const GameRun& run, const std::string& rom_name, const std::string& what) {
    check(run.error.empty() && run.exit_code == evermore::test::kUnknownRomExit,
          what + ": ends with exit code 2, is " + std::to_string(run.exit_code) + " " + run.error);
    check(has(run.log, rom_name), what + ": the log names " + rom_name + ":\n" + run.log);
}

}  // namespace

// Program, ROM and user folder with umlauts, Cyrillic letters and spaces. The launcher's part is in test_launcher.cpp.
EVERMORE_TEST(report_folder_names) {
    const auto folder = fresh_folder(u8"report-names Größe Игры 2");
    install_game(folder);
    const auto rom = folder / std::filesystem::u8path(u8"Мой ром für Ärger.sfc");
    write_made_up_rom(rom);
    const std::vector<std::uint8_t> data = made_up_rom(4096);
    // The hash shows that the file was read, not only named.
    const std::string sha1 = sha1_hex(data.data(), data.size());

    const GameRun by_switch = run_game(folder, {"-rom", rom.u8string(), "-check"});
    check_refused(by_switch, rom.filename().u8string(), "-rom");
    check(has(by_switch.log, sha1), "the ROM was read: " + by_switch.log);
    check_refused(run_game(folder, {}), rom.filename().u8string(), "beside the program");

    const std::wstring ini = (folder / "evermore.ini").wstring();
    check(write_setting(ini, "display", "mode", "window") && read_setting(ini, "display", "mode") == "window",
          "evermore.ini written and read");

    Sram card;
    card.bytes[0] = 0x5A;
    save_sram(folder / "evermore.srm", card);
    check(load_sram(folder / "evermore.srm").bytes == card.bytes, "save written and read");

    const auto user = fresh_folder(u8"report-names user Пользователь");
    game::DevState state;
    state.start = "room 49";
    const auto slot = game::devstate_file(game::player_slot_dir({}, user), 1);
    check(game::save_devstate(slot, state) && std::filesystem::exists(slot), "slot written: " + slot.u8string());

    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
    std::filesystem::remove_all(user, ec);
}

// Use without an installer: a plain folder is the whole installation.
EVERMORE_TEST(report_portable) {
    const auto folder = fresh_folder("report-portable");
    const auto elsewhere = fresh_folder("report-portable-roms");
    install_game(folder);
    write_made_up_rom(folder / "beside.sfc");
    check_refused(run_game(folder, {}), "beside.sfc", "found without any setting");

    write_made_up_rom(elsewhere / "from-ini.sfc");
    write_setting(folder / "launcher.ini", "launcher", "rom", (elsewhere / "from-ini.sfc").u8string());
    check_refused(run_game(folder, {}), "from-ini.sfc", "named in launcher.ini");

    write_made_up_rom(elsewhere / "from-switch.sfc");
    check_refused(run_game(folder, {"-rom", (elsewhere / "from-switch.sfc").u8string(), "-check"}), "from-switch.sfc",
                  "named with -rom, no launcher here");

    const auto user = fresh_folder("report-portable-user");
    check(game::player_slot_dir(folder, user) == folder / "slots", "slots beside the program");
    check(game::player_slot_dir(folder / "no-such-folder", user) == user, "no writable program folder: the user's");
    std::ofstream(game::devstate_file(user, 3), std::ios::binary) << "x";
    check(game::player_slot_dir(folder, user) == user, "slots of an earlier version stay where they are");

    std::error_code ec;
    for (const auto& used : {folder, elsewhere, user}) std::filesystem::remove_all(used, ec);
}

// A copied folder leaves no trace: neither the game nor its launcher writes to the registry. The setup does.
EVERMORE_TEST(report_portable_without_registry) {
    const std::filesystem::path repo = std::filesystem::path(__FILE__).parent_path().parent_path();
    int files = 0;
    for (const char* dir : {"engine", "app", "launcher"})
        for (const auto& entry : std::filesystem::recursive_directory_iterator(repo / dir)) {
            const auto extension = entry.path().extension();
            if (extension != ".cpp" && extension != ".h") continue;
            std::vector<std::uint8_t> bytes;
            evermore::test::read_file(entry.path(), bytes);
            const std::string code(bytes.begin(), bytes.end());
            ++files;
            for (const char* write : {"RegSetValue", "RegSetKeyValue", "RegCreateKey", "RegDelete", "SHSetValue"})
                check(!has(code, write), std::string("no ") + write + " in " + entry.path().u8string());
        }
    check(files > 100, "sources read: " + std::to_string(files));
}

// The first lines say what ran where and on what, the last one how far it got.
EVERMORE_TEST(report_start_failure_log) {
    const auto folder = fresh_folder("report-start-log");
    install_game(folder);
    write_made_up_rom(folder / "made-up.sfc");
    const std::vector<std::uint8_t> data = made_up_rom(4096);

    const GameRun run = run_game(folder, {});
    check_refused(run, "made-up.sfc", "start");
    check(run.lines.size() >= 4, "log:\n" + run.log);
    if (run.lines.size() < 4) return;
    check(run.lines[0].rfind("re-evermore ", 0) == 0, "version first: " + run.lines[0]);
    check(run.lines[1].rfind("System: ", 0) == 0 && run.lines[1].size() > 12, "system second: " + run.lines[1]);
    const std::string rom_line = "made-up.sfc: unknown version, SHA1 " + sha1_hex(data.data(), data.size());
    check(has(run.log, rom_line), "the ROM's version: " + run.log);
    check(run.lines.back() == "End: exit code 2 after step: ROM check", "last line: " + run.lines.back());

    const GameRun missing = run_game(folder, {"-rom", (folder / "gone.sfc").u8string(), "-check"});
    check(missing.exit_code == 3 && !missing.lines.empty() &&
              missing.lines.back() == "End: exit code 3 after step: ROM check",
          "a ROM that is not there: " + missing.log);

    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
}

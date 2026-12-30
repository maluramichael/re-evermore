// re-evermore-setup.exe from the outside (setup/setup.cpp, anvil::setup): silent, everything below a test root beside
// the test program, nothing in the profile of the user. Windows only.
#include "platform/os.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

#include "anvil_setup.h"
#include "check.h"
#include "program_run.h"
#include "re/launcher/system.h"
#include "support.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::fresh_folder;
using evermore::test::skip;
using evermore::test::write_made_up_rom;

namespace {

namespace fs = std::filesystem;

constexpr char kUsaRomName[] = "Secret of Evermore (USA).sfc";
constexpr char kSetup[] = "re-evermore-setup.exe";
constexpr bool kOfMachine = false;  // the setup writes for the user only
constexpr int kLimitMs = 90000;     // a guard against a hang, not a measure of speed

fs::path built_setup() {
    return fs::path(evermore::test::exe_dir()) / kSetup;
}

int exit_code(const fs::path& exe, const std::vector<std::string>& args) {
    re::launcher::Run start;
    start.exe = exe.u8string();
    start.args = args;
    start.wait = true;
    start.timeout_ms = kLimitMs;
    return re::launcher::run(start).exit_code;
}

// The installed setup deletes itself and then its folder, about a second after its end.
bool goes_away(const fs::path& path) {
    for (int wait = 0; wait < 100 && fs::exists(path); ++wait) Sleep(100);
    return !fs::exists(path);
}

std::string text(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void write(const fs::path& file, const std::string& content) {
    std::ofstream(file, std::ios::binary) << content;
}

// What the player leaves in the install folder.
constexpr const char* kPlayers[] = {"evermore.ini", "launcher.ini", "evermore.srm"};

// A test root whose name has an umlaut. A new one starts empty.
struct Installation {
    fs::path base = fresh_folder(u8"setup-test Größe");
    fs::path root = base / "root", app = root / "app";
    fs::path menu = root / "startmenu" / "re-evermore" / "re-evermore.lnk";
    fs::path desktop = root / "desktop" / "re-evermore.lnk";

    int run(const fs::path& exe, std::vector<std::string> args) const {
        args.insert(args.end(), {"/S", "/testroot", root.u8string()});
        return exit_code(exe, args);
    }
    int install(const std::vector<std::string>& args) const { return run(built_setup(), args); }

    // The installed copy, as the Apps entry starts it.
    void uninstall() const {
        const fs::path own = app / kSetup;
        const int code = run(own, {"/uninstall"});
        check(code == 0, "uninstall ends with 0, is " + std::to_string(code));
        check(goes_away(own), "the installed setup is gone");
    }

    std::string rom_path() const {
        const re::setup::Places places = re::setup::places_for(re::setup::packed_spec(), "", root.u8string());
        return re::launcher::registry_value(kOfMachine, places.apps_key, "RomPath");
    }
};

}  // namespace

// The setup carries our two programs and licence texts, so no release holds anything of the original.
EVERMORE_TEST(report_no_original_content) {
    const std::vector<std::string> ours = {"re-evermore.exe", "re-evermore-launcher.exe", "LICENSE.txt",
                                           "NOTICE.txt",      "LICENSE-third-party.txt",  "LICENSE-font.txt"};
    std::vector<std::string> packed;
    for (const re::setup::File& file : re::setup::packed_spec().files) packed.push_back(file.name);
    check(packed == ours, "the setup holds our programs and the licence texts only");
}

// The numbers come from anvil_add_setup: 2002 and up in the order of setup/CMakeLists.txt.
EVERMORE_TEST(setup_carries_license_texts) {
    const HMODULE setup = LoadLibraryExW(built_setup().c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    check(setup != nullptr, "the setup loaded as a file");
    if (!setup) return;
    const std::pair<int, std::string_view> texts[] = {
        {2002, "Apache License"}, {2003, "keep this notice"}, {2004, "ares team"}, {2005, "SIL OPEN FONT LICENSE"}};
    for (const auto& [id, needle] : texts) {
        const HRSRC found = FindResourceW(setup, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));  // RT_RCDATA
        const HGLOBAL res = found ? LoadResource(setup, found) : nullptr;
        const char* data = res ? static_cast<const char*>(LockResource(res)) : nullptr;
        check(data && std::string_view(data, SizeofResource(setup, found)).find(needle) != std::string_view::npos,
              "licence text " + std::to_string(id) + " in the setup");
    }
    FreeLibrary(setup);
}

EVERMORE_TEST(setup_rejects_bad_roms) {
    const Installation setup;
    check(setup.install({}) == 3, "3 without a ROM");
    const fs::path rom = setup.base / "junk.sfc";
    for (const char* name : {"/rom", "/game"}) {
        check(setup.install({name, "Z:\\missing.sfc"}) == 3, std::string("3 for a missing ROM with ") + name);
        write_made_up_rom(rom);
        check(setup.install({name, rom.u8string()}) == 2, std::string("2 for an unknown ROM with ") + name);
    }
    check(!fs::exists(setup.app), "nothing was installed");
}

EVERMORE_TEST_DATA(setup_rejects_unsupported_release) {
    const fs::path us = fs::absolute(evermore::test::rom_file(rom_dir, kUsaRomName));
    if (!fs::exists(us)) return skip("no US ROM in the ROM folder");
    const Installation setup;
    check(setup.install({"/rom", us.u8string()}) == 2, "2 for the US release, which is not supported yet");
}

// Install, update, uninstall: the programs come and go, what the player has made stays. Needs no real ROM (/force).
EVERMORE_TEST(setup_round_trip) {
    const Installation setup;
    const fs::path rom = setup.base / fs::u8path(u8"Мой ром.sfc");
    write_made_up_rom(rom);
    std::vector<std::string> installed = {kSetup};
    for (const re::setup::File& file : re::setup::packed_spec().files) installed.push_back(file.name);

    check(setup.install({"/game", rom.u8string(), "/force", "/desktop"}) == 0, "install ends with 0");
    for (const std::string& name : installed) check(fs::exists(setup.app / name), name + " is there");
    check(fs::exists(setup.menu) && fs::exists(setup.desktop), "both links are there");

    for (const char* name : kPlayers) write(setup.app / name, "my");
    write(setup.app / "evermore.log", "log");
    write(setup.app / "LICENSE.txt", "of an older version");
    check(setup.install({"/game", rom.u8string(), "/force"}) == 0, "the update ends with 0");
    check(text(setup.app / "LICENSE.txt") != "of an older version", "the update replaces the files");
    for (const char* name : kPlayers) check(text(setup.app / name) == "my", std::string(name) + " after the update");

    setup.uninstall();
    for (const std::string& name : installed) check(!fs::exists(setup.app / name), name + " is gone");
    check(!fs::exists(setup.menu) && !fs::exists(setup.desktop), "both links are gone");
    check(!fs::exists(setup.app / "evermore.log"), "the log is gone");
    check(setup.rom_path().empty(), "the Apps entry is gone");
    for (const char* name : kPlayers) check(text(setup.app / name) == "my", std::string(name) + " is kept");
}

EVERMORE_TEST_DATA(setup_takes_rom_and_game) {
    const std::string rom = fs::absolute(evermore::test::rom_file(rom_dir)).make_preferred().u8string();
    for (const char* name : {"/rom", "/game"}) {
        const Installation setup;
        check(setup.install({name, rom}) == 0, std::string("0 with ") + name);
        check(setup.rom_path() == rom, "the Apps entry names the ROM: " + setup.rom_path());
        check(exit_code(setup.app / "re-evermore.exe", {"-rom", rom, "-check"}) == 0, "the installed engine takes it");
        setup.uninstall();
        check(goes_away(setup.app), "nothing is left");
    }
}

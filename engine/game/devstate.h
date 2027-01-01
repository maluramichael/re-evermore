#pragma once
// Slots of the developer keys as a file, so they survive a restart of the program. Instead of serializing every
// scene, it holds what the flow started with, with which ROM, and all inputs since the start (as run lengths);
// loading replays them (Flow, spread over several passes of the main loop, game/dev_slots.h). This works as long
// as the scenes are deterministic; if the code of a scene changes, an old slot ends up at a different place.
// Beside the file lies a preview picture at half size (slot<n>.bmp).
//
// Format (text), version 3:
//   re-evermore devstate 3
//   start <description of the start, e.g. boot or checkpoint 23-vorspann-podunk-einblenden>
//   rom <SHA1 of the headerless ROM it was played with>
//   scene <name of the scene when saving, may contain spaces>
//   map <map or -1>
//   frame <frame F as in the oracle>
//   hz <logic rate when saving>
//   saved <local time when saving, YYYY-MM-DD hh:mm:ss>
//   inputs <number of logic frames>
//   <count> <pad bits hex>       per run of equal inputs
// Version 2 has no rom line, version 1 only start and inputs; both stay readable. Without rom the Europe ROM
// (kEuropeRomSha1) applies: up to version 3 the engine accepted only that one (rom/rom_check.h), so all older
// slots come from it.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace evermore::game {

constexpr int kDevStateVersion = 3;
// At most this many logic frames in a slot (a good eleven hours of play at 50 Hz): upper bound when writing,
// against broken numbers when reading, and when replaying.
constexpr std::size_t kMaxDevStateInputs = 2'000'000;

// The map can be absent in an old header. A recorded value of -1 means the scene had no map.
struct DevStateMeta {
    std::string scene;
    std::optional<int> map;
    int frame = -1;
    int logic_hz = 0;
    std::string saved;
};

struct DevState {
    int version = kDevStateVersion;
    std::string start;
    std::string rom;  // SHA1 of the ROM; kEuropeRomSha1 for version 1 and 2
    DevStateMeta meta;
    std::size_t ticks = 0;              // number of logic frames per the header
    std::vector<std::uint16_t> inputs;  // empty after load_devstate_header
};

// Folder of the slots: in the work tree of the repo .local/devstates (first ancestor of the exe folder with .local
// and .git), otherwise player_slot_dir with the user folder (%LOCALAPPDATA%\re-evermore\devstates).
std::filesystem::path devstate_dir(const std::filesystem::path& exe_dir);
// A player's slots lie in slots beside the program, so a copied folder is a whole installation. Slots of an earlier
// version stay in user_dir, and so do new ones when the program folder takes no files.
std::filesystem::path player_slot_dir(const std::filesystem::path& exe_dir, const std::filesystem::path& user_dir);
std::filesystem::path devstate_file(const std::filesystem::path& dir, int slot);
std::filesystem::path devstate_preview_file(const std::filesystem::path& dir, int slot);

// Always writes version 3 with s.inputs (s.ticks and s.version do not count). false on a write error or more than
// kMaxDevStateInputs inputs (an existing file then stays unchanged).
bool save_devstate(const std::filesystem::path& file, const DevState& s);

// Reads a slot file in portions: open reads the bytes (9 MB for 2 million runs, a few milliseconds) and the header,
// advance parses the runs until stop() returns true. Parsing 2 million runs in one go takes a good 50 ms
// (tests/test_game.cpp, game_devstate_limit_and_load_time); so in the game tick it runs on a time budget (game.h).
class DevStateReader {
public:
    enum class Status : std::uint8_t { Reading, Done, Broken };

    DevStateReader() = default;
    DevStateReader(const DevStateReader&) = delete;  // rest_ points into bytes_
    DevStateReader& operator=(const DevStateReader&) = delete;

    // false if the file is missing, too large or the header does not fit.
    bool open(const std::filesystem::path& file);
    // Header (start, rom, metadata, ticks); inputs grows with advance.
    const DevState& state() const { return state_; }
    // Parses runs until all are read or stop() returns true (asked after every line, so at least one line per
    // call); empty stop: to the end.
    Status advance(const std::function<bool()>& stop);
    // Share of the runs read, in percent (by bytes).
    int percent() const;
    DevState take() { return std::move(state_); }

private:
    std::string bytes_;
    std::string_view rest_;
    std::size_t body_ = 0;   // bytes of the runs
    std::size_t lines_ = 0;  // run lines read
    DevState state_;
    Status status_ = Status::Broken;
};

// false if the file is missing or does not fit; out then stays unchanged (DevStateReader in one go).
bool load_devstate(const std::filesystem::path& file, DevState& out);
// Header only (for the menu at program start, reads at most 4 KiB): inputs stays empty, ticks from the inputs
// line.
bool load_devstate_header(const std::filesystem::path& file, DevState& out);
// Deletes slot file and preview picture; false if one of them existed and could not be deleted.
bool remove_devstate(const std::filesystem::path& dir, int slot);

}  // namespace evermore::game

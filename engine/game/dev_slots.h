#pragma once
// The nine slots of the developer tools (F5/F9, menu with Esc or F10): per slot a snapshot in memory of this run
// and, if a folder is set, the slot file with metadata and preview picture beside it (game/devstate.h). At program
// start DevSlots reads only the headers and preview pictures; the inputs are read on load (read_inputs).
// State of the developer tools, not of the game: none of it gets into scenes or PpuState.
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "debug/debug_keys.h"
#include "game/devstate.h"
#include "game/flow.h"
#include "gfx/image.h"

namespace evermore::game {

struct SlotRecord {
    std::optional<Snapshot> memory;  // in memory of this run: loads at once
    bool file = false;               // slot file present (header readable)
    std::string start;               // start of the flow the slot belongs to
    std::string rom;                 // SHA1 of the ROM it was played with
    DevStateMeta meta;
    std::size_t ticks = 0;  // logic frames since the start
    Image preview;          // half picture size; empty: none

    bool used() const { return memory.has_value() || file; }
};

enum class SlotFile : std::uint8_t { Ok, Missing, Broken, OtherStart, OtherRom };
enum class SlotSave : std::uint8_t { Saved, MemoryOnly, NoFile, TooLong, Unreplayable };
enum class SlotErase : std::uint8_t { Erased, Empty, Failed };

// Opens a slot file for replay and checks header, ROM and start (slots and -load, game/startup.h); reader then
// reads the inputs in portions (Broken can still come while reading the runs).
SlotFile open_devstate(const std::filesystem::path& file, const std::string& rom, const std::string& start,
                       DevStateReader& reader);

class DevSlots {
public:
    // dir empty: slots only in memory. start: start of this run (boot, room 49, checkpoint ...). rom: SHA1 of the
    // loaded ROM; slots of another ROM are visible but not loadable.
    DevSlots(std::filesystem::path dir, std::string start, std::string rom);

    const SlotRecord& at(int slot) const;
    const std::string& start() const { return start_; }
    const std::string& rom() const { return rom_; }
    // The slot fits this run (same start, same ROM).
    bool loadable(int slot) const;

    // With a slot directory, a failed save leaves the previous slot intact in memory and on disk.
    // A run that cannot be replayed can only be saved when there is no slot directory.
    SlotSave save(int slot, Snapshot snap, const DevStateMeta& meta, Image preview);
    // Deletes memory, file and preview picture. Failed: the file could not be deleted, the slot stays taken.
    SlotErase remove(int slot);
    // open_devstate for the file of the slot with ROM and start of this run.
    SlotFile open_file(int slot, DevStateReader& reader) const;
    // The same in one go.
    SlotFile read_inputs(int slot, std::vector<std::uint16_t>& inputs) const;
    // After the replay: the state is now in memory too, the next load is instant.
    void keep(int slot, Snapshot snap);

private:
    SlotRecord& rec(int slot);
    void scan(int slot);

    std::filesystem::path dir_;
    std::string start_;
    std::string rom_;
    std::array<SlotRecord, debug::kDevSlots> slots_;
};

// Local time as in the slot file: "2026-12-06 14:03:12".
std::string local_time_text();
// Play time from logic frames and rate: "0:42", "1:02:03"; "?" without a rate.
std::string play_time_text(std::size_t ticks, int logic_hz);
// Line of the slot in the menu (at most kSlotLabelChars characters): "3 FIELD", "4 EMPTY".
constexpr std::size_t kSlotLabelChars = 14;
std::string slot_label(int slot, const SlotRecord& r);
// Details of the chosen slot in the menu; start and rom: those of this run (foreign ones are named).
std::vector<std::string> slot_details(const SlotRecord& r, const std::string& start, const std::string& rom);

}  // namespace evermore::game

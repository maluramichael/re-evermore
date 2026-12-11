#include "game/startup.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <string_view>

#include "core/strings.h"
#include "core/utf8.h"
#include "game/checkpoint.h"
#include "game/dev_slots.h"
#include "game/devstate.h"
#include "game/field_stage.h"
#include "game/menu_stages.h"
#include "world/room.h"

namespace evermore::game {
namespace {

constexpr std::string_view kRoomStart = "room ";
constexpr std::string_view kCheckpointStart = "checkpoint ";

bool plain_folder_name(std::string_view name) {
    return !name.empty() && std::all_of(name.begin(), name.end(), [](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_';
    });
}

// "1" bis "9": ein Platz. Alles andere ist ein Pfad (auch "slot1.txt").
int slot_number(const std::wstring& what) {
    return what.size() == 1 && what[0] >= L'1' && what[0] < L'1' + debug::kDevSlots ? what[0] - L'0' : 0;
}

}  // namespace

std::unique_ptr<Scene> first_scene(GameData& data, const std::filesystem::path& rom_file, std::optional<int> room,
                                   const std::string& checkpoint, std::string& name, std::string& error) {
    if (!checkpoint.empty()) {
        const auto root = oracle_root(rom_file);
        const auto dir = find_checkpoint(root, checkpoint);
        if (dir.empty()) {
            error = "-start: checkpoint " + checkpoint + " not found under " + root.string();
            return nullptr;
        }
        name = std::string(kCheckpointStart) + dir.filename().string();
        return scene_from_checkpoint(data, dir, error);
    }
    if (room) {
        data.load_room(*room);
        name = std::string(kRoomStart) + std::to_string(*room);
        return std::make_unique<FieldStage>(*data.room(*room), FieldStage::Start{});
    }
    name = "boot";
    return std::make_unique<BootStage>(data);
}

bool find_load(const std::wstring& what, const std::filesystem::path& dir, LoadSource& out, std::string& error) {
    out.slot = slot_number(what);
    out.file = out.slot > 0 ? devstate_file(dir, out.slot) : std::filesystem::path(what);
    DevState head;
    if (!load_devstate_header(out.file, head)) {
        error = "-load: no save state in " + narrow(out.file.wstring());
        return false;
    }
    out.start = head.start;
    return true;
}

bool adopt_start(const std::string& start, std::optional<int>& room, std::string& checkpoint) {
    const std::string_view s = start;
    if (starts_with(s, kCheckpointStart)) {
        const std::string_view name = s.substr(kCheckpointStart.size());
        if (!plain_folder_name(name)) return false;
        checkpoint = name;
    } else if (starts_with(s, kRoomStart)) {
        int id = -1;
        const char* end = s.data() + s.size();
        const auto [p, ec] = std::from_chars(s.data() + kRoomStart.size(), end, id);
        if (ec == std::errc() && p == end && id >= 0 && id < kRoomCount) room = id;
    }
    return true;
}

bool read_load(const LoadSource& source, const std::string& rom, const std::string& start,
               std::vector<std::uint16_t>& inputs, std::string& error) {
    DevStateReader reader;
    const std::string file = narrow(source.file.wstring());
    switch (open_devstate(source.file, rom, start, reader)) {
        case SlotFile::Ok:
            break;
        case SlotFile::OtherStart:
            error = "-load: " + file + " belongs to the start \"" + source.start + "\", this run starts at \"" + start +
                    "\"";
            return false;
        case SlotFile::OtherRom:
            error = "-load: " + file + " was saved with another ROM";
            return false;
        case SlotFile::Missing:
        case SlotFile::Broken:
            error = "-load: " + file + " is broken";
            return false;
    }
    if (reader.advance(nullptr) != DevStateReader::Status::Done) {
        error = "-load: " + file + " is broken";
        return false;
    }
    inputs = reader.take().inputs;
    return true;
}

}  // namespace evermore::game

#include "game/teleport.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <utility>

#include "core/bytes.h"
#include "game/flow.h"
#include "game/game_data.h"
#include "game/intro_stage.h"
#include "game/menu_stages.h"
#include "game/scene_carry.h"
#include "scene/pad.h"
#include "script/memory.h"

namespace evermore::game {
namespace {

// Map scripts lie in this part of the ROM (the CHANGE_MAP instructions of all enter and trigger scripts: $13E82E to
// $1CE618 in the Europe ROM).
constexpr std::size_t kScriptsFrom = 0x130000, kScriptsTo = 0x1D0000;
constexpr std::uint8_t kChangeMap = 0x22;
constexpr std::uint16_t kSolidNibble = 0x000F;  // collision word of a stamp, as in world/movement

struct Cells {
    const Room& room;
    bool free(int col, int row) const {
        if (col < 0 || row < 0 || col >= room.width || row >= room.height) return false;
        const int k = (room.grid[static_cast<std::size_t>(row) * room.width + col] - room.width * room.height * 2) / 8;
        if (k < 0 || static_cast<std::size_t>(k) >= room.stamps.size()) return false;
        return (room.stamps[static_cast<std::size_t>(k)].collision & kSolidNibble) == 0;
    }
    // Free with its four neighbours: room for the boy and the dog.
    bool open(int col, int row) const {
        return free(col, row) && free(col - 1, row) && free(col + 1, row) && free(col, row - 1) && free(col, row + 1);
    }
};

Spot middle_of_cell(int col, int row) {
    return {static_cast<std::uint16_t>(col * 16 + 8), static_cast<std::uint16_t>(row * 16 + 8)};
}

// The cell of the largest connected open area that lies nearest to its centre.
Spot largest_area(const Cells& c) {
    const int w = c.room.width, h = c.room.height;
    std::vector<char> seen(static_cast<std::size_t>(w * h), 0);
    std::vector<int> best;
    for (int start = 0; start < w * h; ++start) {
        if (seen[static_cast<std::size_t>(start)] || !c.open(start % w, start / w)) continue;
        std::vector<int> area = {start};
        seen[static_cast<std::size_t>(start)] = 1;
        for (std::size_t i = 0; i < area.size(); ++i) {
            const int col = area[i] % w, row = area[i] / w;
            for (const auto& [dx, dy] : {std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}}) {
                if (!c.open(col + dx, row + dy)) continue;
                const int at = (row + dy) * w + col + dx;
                if (seen[static_cast<std::size_t>(at)]) continue;
                seen[static_cast<std::size_t>(at)] = 1;
                area.push_back(at);
            }
        }
        if (area.size() > best.size()) best = std::move(area);
    }
    if (best.empty()) return middle_of_cell(w / 2, h / 2);
    long long sx = 0, sy = 0;
    for (const int at : best) sx += at % w, sy += at / w;
    const int cx = static_cast<int>(sx / static_cast<long long>(best.size()));
    const int cy = static_cast<int>(sy / static_cast<long long>(best.size()));
    const auto far = [w, cx, cy](int at) { return std::abs(at % w - cx) + std::abs(at / w - cy); };
    const int at = *std::min_element(best.begin(), best.end(), [&far](int a, int b) { return far(a) < far(b); });
    return middle_of_cell(at % w, at / w);
}

}  // namespace

Spot teleport_spot(Bytes rom, const Room& room) {
    const Cells cells{room};
    // Byte pattern of CHANGE_MAP: $22, x and y in units of 8 pixels, map as a word.
    // ponytail: a byte scan, not a disassembly; a false hit only counts if it is open ground on this very map.
    std::map<std::pair<int, int>, int> found;
    const std::size_t end = std::min(kScriptsTo, rom.size() > 4 ? rom.size() - 4 : 0);
    for (std::size_t at = kScriptsFrom; at < end; ++at) {
        if (rom[at] != kChangeMap || rom[at + 3] != room.index || rom[at + 4] != 0) continue;
        const int x = rom[at + 1] * 8, y = rom[at + 2] * 8;
        if (cells.open(x / 16, y / 16)) ++found[{x, y}];
    }
    if (found.empty()) return largest_area(cells);
    const auto best =
        std::max_element(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    return {static_cast<std::uint16_t>(best->first.first), static_cast<std::uint16_t>(best->first.second)};
}

std::unique_ptr<FieldStage> new_game_stage(const GameData& data) {
    // The title to "Press START" and one press of START; its state goes to the prologue as after the name entry.
    constexpr int kPressLimit = 600;
    BootStage title(data);
    while (title.frame() < kTitlePressStartFrame) title.step(0);
    for (int i = 0; i < kPressLimit && title.exit() == SceneExit::None; ++i)
        title.step(i % 2 ? static_cast<std::uint16_t>(Pad::Start) : std::uint16_t{0});
    if (title.exit() == SceneExit::None) return nullptr;
    constexpr std::uint8_t kBoy[] = {'B', 'o', 'y'};
    const auto carry = carry_with_name(title.carry(), false, kBoy);
    if (!carry) return nullptr;
    Flow flow(data, std::make_unique<IntroStage>(data, title.next_first_frame(), title.song(), title.ppu(), carry));
    flow.skip_film();
    if (flow.scene().kind() != SceneKind::Field) return nullptr;
    const auto& field = static_cast<const FieldStage&>(flow.scene());
    if (!field.script_map()) return nullptr;
    return std::unique_ptr<FieldStage>(static_cast<FieldStage*>(field.clone().release()));
}

namespace {

// Every weapon, alchemy formula, ingredient, item, piece of gear, ammunition and plenty of money.
void give_everything(const menu::RingRom& rom, evermore::span<std::uint8_t> wram) {
    // Addresses as the ring menu reads them (menu/ring_lists.cpp, docs/ring-menu.md of secret-of-evermore-re).
    using namespace menu;  // the inventory addresses
    constexpr std::size_t kWeaponCount = 13, kEnd = 0x2348;
    constexpr std::uint8_t kPlenty = 99;
    constexpr std::uint32_t kMoneyEach = 999999;
    if (wram.size() < script::kWramSize) return;
    for (std::uint16_t x = 2; x <= 2 * kWeaponCount; x += 2) {
        const menu::RamFlag flag = rom.weapon_owned(x);
        if (flag.address + 1u < wram.size())
            write_u16(wram, flag.address, static_cast<std::uint16_t>(read_u16(wram, flag.address) | flag.mask));
    }
    std::fill_n(wram.begin() + kAlchemyFlags, 5, std::uint8_t{0xFF});
    // The nine places of the alchemy ring: the first nine formulas (a place holds the byte offset of its formula).
    for (std::size_t i = 0; i < menu::kFormulaSlotCount; ++i)
        wram[menu::kFormulaSlots + i] = static_cast<std::uint8_t>(2 * i);
    std::fill(wram.begin() + kIngredients, wram.begin() + kItemCounts, kPlenty);
    std::fill(wram.begin() + kItemCounts, wram.begin() + kGearCounts, kPlenty);
    std::fill(wram.begin() + kGearCounts, wram.begin() + kAmmoCounts, std::uint8_t{1});
    std::fill(wram.begin() + kAmmoCounts, wram.begin() + kEnd, kPlenty);
    for (std::size_t currency = 0; currency < 4; ++currency) write_u24(wram, script::kMoney + 3 * currency, kMoneyEach);
}

}  // namespace

std::unique_ptr<FieldStage> teleport_stage(const GameData& data, const FieldStage& from, const Room& map, Kit kit) {
    constexpr std::size_t kWeaponByte = 0x235F;  // the map loader equips from it
    const auto wram = from.wram();
    std::vector<std::uint8_t> memory(wram.begin(), wram.end());
    if (memory.size() < script::kWramSize) return nullptr;
    if (kit == Kit::Everything) give_everything(data.ring_tables(), memory);
    if (memory[kWeaponByte] == 0) memory[kWeaponByte] = 2;
    // Jumped out of a game over: boy and dog are back on their feet. HP at +$2A, the maximum in the record (+$60).
    constexpr std::size_t kHp = 0x2A, kRecord = 0x60, kRecordMaxHp = 0x0F;
    for (const std::size_t figure : {script::kBoyEntity, script::kDogEntity})
        if (peek_u16(memory, figure + kHp) == 0)
            write_u16(memory, figure + kHp, peek_u16(memory, peek_u16(memory, figure + kRecord) + kRecordMaxHp));
    const Spot at = teleport_spot(data.rom(), map);
    return from.teleported(map.index, at.x, at.y, std::move(memory));
}

}  // namespace evermore::game

#include "game_support.h"

#include <tuple>
#include <utility>

#include "support.h"

namespace evermore {
namespace test {

bool same_regs(const PpuRegs& a, const PpuRegs& b) {
    auto key = [](const PpuRegs& r) {
        return std::make_tuple(r.inidisp, r.obsel, r.oamaddl, r.oamaddh, r.bgmode, r.mosaic, r.bgsc, r.bg12nba,
                               r.bg34nba, r.hofs, r.vofs, r.m7sel, r.m7a, r.m7b, r.m7c, r.m7d, r.m7x, r.m7y, r.m7hofs,
                               r.m7vofs, r.w12sel, r.w34sel, r.wobjsel, r.wh0, r.wh1, r.wh2, r.wh3, r.wbglog, r.wobjlog,
                               r.tm, r.ts, r.tmw, r.tsw, r.cgwsel, r.cgadsub, r.fixed_color, r.setini);
    };
    return key(a) == key(b);
}

bool same_ppu(const PpuState& a, const PpuState& b) {
    if (a.vram != b.vram || a.cgram != b.cgram || a.oam != b.oam || !same_regs(a.regs, b.regs)) return false;
    if (a.lines.size() != b.lines.size()) return false;
    for (std::size_t i = 0; i < a.lines.size(); ++i)
        if (a.lines[i].line != b.lines[i].line || !same_regs(a.lines[i].regs, b.lines[i].regs)) return false;
    return true;
}

void tap(game::Game& game, FakeKeys& keys, int vk) {
    keys.down[static_cast<std::size_t>(vk)] = true;
    game.update(keys.query(), 0);
    keys.down[static_cast<std::size_t>(vk)] = false;
    game.update(keys.query(), 0);
}

std::unique_ptr<game::GameData> game_data(const std::string& rom_dir, const Sram& sram) {
    auto rom = load_europe_rom(rom_dir);
    if (rom.empty()) return nullptr;
    return std::make_unique<game::GameData>(std::move(rom), sram);
}

}  // namespace test
}  // namespace evermore

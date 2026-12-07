#pragma once
// Hilfen der Tests zum Ablauf mit Entwicklerwerkzeugen (tests/test_game.cpp, tests/test_dev_slots.cpp): Tastenzustand
// ohne Fenster, Byte-Gleichheit zweier PpuStates, eine Taste antippen, Spieldaten laden.
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "debug/debug_keys.h"
#include "game/game.h"
#include "game/game_data.h"
#include "gfx/ppu.h"
#include "save/sram.h"

namespace evermore::test {

// Tastenzustand zum Hineinschreiben, ohne Fenster.
struct FakeKeys {
    std::vector<bool> down = std::vector<bool>(256);
    debug::KeyDown query() const {
        return [this](int vk) { return vk >= 0 && vk < 256 && down[static_cast<std::size_t>(vk)]; };
    }
};

// Byte-Gleichheit zweier Bildzustände: Speicher, zeilenweise Änderungen und alle Register einzeln (PpuRegs hat
// Füllbytes, deshalb kein memcmp).
bool same_regs(const PpuRegs& a, const PpuRegs& b);
bool same_ppu(const PpuState& a, const PpuState& b);

// Ein Durchlauf mit gedrückter Taste und einer danach losgelassen (die Entwicklertasten wirken auf die Flanke).
void tap(game::Game& game, FakeKeys& keys, int vk);

// Spieldaten aus der Europa-ROM im Ordner; nullptr ohne ROM.
std::unique_ptr<game::GameData> game_data(const std::string& rom_dir, const Sram& sram = {});

}  // namespace evermore::test

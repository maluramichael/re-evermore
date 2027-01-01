#pragma once
// Helpers of the tests of the run with developer tools (tests/test_game.cpp, tests/test_dev_slots.cpp): key state
// without a window, byte equality of two PpuStates, tapping a key, loading game data, sound as a log.
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "debug/debug_keys.h"
#include "game/game.h"
#include "game/game_data.h"
#include "gfx/ppu.h"
#include "save/sram.h"

namespace evermore::test {

// Key state to write into, without a window.
struct FakeKeys {
    std::vector<bool> down = std::vector<bool>(256);
    debug::KeyDown query() const {
        return [this](int vk) { return vk >= 0 && vk < 256 && down[static_cast<std::size_t>(vk)]; };
    }
};

// Byte equality of two frame states: memory, per line changes and every register one by one (PpuRegs has
// padding bytes, so no memcmp).
bool same_regs(const PpuRegs& a, const PpuRegs& b);
bool same_ppu(const PpuState& a, const PpuState& b);

// One pass with the key pressed and one after with it released (the developer keys act on the edge).
void tap(game::Game& game, FakeKeys& keys, int vk);

// Game data from the Europe ROM in the folder; nullptr without ROM.
std::unique_ptr<game::GameData> game_data(const std::string& rom_dir, const Sram& sram = {});

// Sound of the run as a log instead of a sound chip: what arrives in which order.
struct SoundLog final : game::SoundSink {
    std::function<void(const SoundCommand&)> on_command;
    std::function<void(int song)> on_song;  // in addition, e.g. to remember the frame of the scene
    std::vector<int> songs;
    std::vector<SoundCommand> commands;
    int resets = 0, steps = 0;

    void reset(bool) override { ++resets; }
    void command(const SoundCommand& c) override {
        commands.push_back(c);
        if (on_command) on_command(c);
    }
    void song(int song) override {
        songs.push_back(song);
        if (on_song) on_song(song);
    }
    void step(bool) override { ++steps; }
};

}  // namespace evermore::test

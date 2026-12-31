#pragma once
// Prologue (Slice 1, step S5, docs/plan.md): Podunk 1965 (map 49), mansion 1965 (2), cinema 1995 (50),
// mansion 1995 (3), lab and Omnitopia (70) through "Now what?", driven by the game's scripts in the script VM.
//
// Shares the main loop, script command host and SNES output with the map scene (scene/script_map). This
// defines the new game it starts with and its ending condition. It runs as a film without a player character.
// As in the original, buttons end pauses and text prompts that wait for a press.
//
// The demo of the title is the same new game: with flag $49A the enter script of map 49 goes to its maps (24, 10, 25,
// 26, 16, 84) instead of the prologue (docs/slice/eingaben.md, section Demo).
#include <array>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>
#include "core/span.h"

#include "scene/script_map.h"

namespace evermore {

class IntroScene final : public ScriptMap {
public:
    static constexpr int kFirstMap = 49;
    // Prologue maps in transition order. The caller reads them before the game tick (read_room throws on bad
    // data) and passes them in through RoomLookup.
    static constexpr std::array<int, 5> kMaps = {49, 2, 50, 3, 70};
    // After Game Over with flag $499, map 49's start script jumps straight to the jungle (map 56), where the
    // film ends.
    static constexpr int kRetryMap = 56;
    // In the oracle, the game loads map 49 in frame 2619 (new game, loader in forced blank). The first main loop
    // pass is frame 2647. Measurements (secret-of-evermore-re tools/mesen/intro_loader_waits.lua) show only
    // computation through frame 2645, which the engine skips (docs/plan.md, lost ticks). Two actual waits follow
    // ($80858C from $8F889E and $8F894C) while the loader draws the HUD ($8F8979), because bit 0 of $0B29 remains
    // set from name entry. Later loaders (maps 2, 50, 3, 70) have no waits of their own. Blanking and frame waits
    // afterward belong to script commands.
    static constexpr int kOracleLoadFrame = 2619;

    // rom: Scripts and text (must outlive the scene). rooms: Maps in kMaps (same lifetime). memory: VM memory on
    // leaving name entry (128 KiB, $7E0000 at 0). before: Frame at that point (VRAM leftovers, colors).
    // load_frame: Frame in which the new game loads map 49. The display stays off until the first pass.
    // carry: SNES output from the title map (bank $7F, streaming buffers), separate from game state. nullptr
    // uses memory (a WRAM dump includes both).
    // slot: Load a saved game (restore_slot) in place of a new game and run its map's loader and script as on
    // any map change. Ends when that script finishes.
    IntroScene(Bytes rom, RoomLookup rooms, evermore::span<const std::uint8_t> memory, const PpuState& before,
               int load_frame = kOracleLoadFrame, const FieldCarry* carry = nullptr, const SaveSlot* slot = nullptr);
    // VM memory after title and name entry when no dump is available: Flag $492 without a save, camera as at
    // the end of the title scene (checkpoint 20 dump: $BF, $59, $242B = $200, $242F = $10).
    static std::vector<std::uint8_t> start_memory(bool save_present);

    void step(std::uint16_t buttons = 0) { ScriptMap::step(buttons); }
    // Tick ($0B19) of the first pass: Counter from the supplied memory plus one.
    std::uint32_t first_pass_tick() const { return first_pass_tick_; }
    // The script for map 70 (the jungle after Game Over) finished. The player has control
    // (checkpoint erste-spielbare-karte).
    bool done() const;
    // The film is the demo of the title, not the prologue (script::kDemoFlag): it never gets to done(). It ends with
    // opcode $AB (restarts) or, after START, with the fade of ScriptMap::leaving.
    bool demo() const { return demo_; }
    bool restarts() const { return restarts_; }

    // Called at the start of each pass (after $0B19++, before the runner), at the point captured by the recording.
    std::function<void(const IntroScene&)> on_pass;
    // Test seam: Random state on entering the lightning pass at $90DE81. The original advances it in the idle
    // loop as often as CPU time allows, which affects the shape of the lightning and the sprite slots it uses.
    // Normal gameplay never sets the seam.
    void set_bolt_rng(std::function<void(script::Vm&)> source) { actors_.before_bolts = std::move(source); }

private:
    void pass_begins() override {
        if (on_pass) on_pass(*this);
    }
    void keep_previous_grid(evermore::span<const std::uint8_t> bank7f);

    std::uint32_t first_pass_tick_ = 0;
    bool demo_ = false, restarts_ = false;
    int slot_map_ = -1;  // Loaded save's map, otherwise -1
};

}  // namespace evermore

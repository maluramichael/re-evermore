#pragma once
// Scene flow in game order: logo and title, with START the name entry (with a valid save the load menu first),
// then the first map of the intro. One step is one logic frame; the rate (50 or 60 Hz) and the developer keys lie
// above (game/game.h).
//
// Snapshots for development: the whole state of the flow is the current scene (state and SNES output) plus
// counters. The flow also remembers all inputs since the start; with them a state can be restored even after a
// restart of the program (game/devstate.h), as long as the scenes are deterministic.
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "game/game_data.h"
#include "game/scene.h"

namespace evermore::game {

struct Snapshot {
    std::unique_ptr<Scene> scene;
    std::unique_ptr<Scene> entry;  // state at entry into the scene (restart of the scene)
    std::vector<std::uint16_t> inputs;
    std::size_t entry_ticks = 0;
    bool memory_only = false;
};

// Test seam name entry -> intro, only for comparison with an oracle run, the game never sets it: it may align the
// handover to the intro where the original depends on the player's input instead of the game state. The frame
// counter of the figure loop $0F38 on leaving the title depends in the original on when START comes and how many
// ticks were lost until then; the flow does not rebuild lost ticks (docs/plan.md), so the comparison aligns it
// here, as it also takes over the input times of the oracle (tests/test_e2e.cpp).
using IntroSeam = std::function<void(SceneCarry& carry)>;

// Frame of the title with "Press START" (checkpoint 16-titel-press-start): logo and title are a movie until then.
constexpr int kTitlePressStartFrame = 2121;
// skip_film never plays more logic frames than this (the whole intro has a good 16000 passes).
constexpr int kMaxSkipSteps = 60000;

class Flow {
public:
    // first: first scene (logo at power on or an entry in the middle of the slice). The map of the intro must be
    // loaded in data (GameData always loads it). seam: empty in the game, see IntroSeam.
    Flow(const GameData& data, std::unique_ptr<Scene> first, IntroSeam seam = {});
    Flow(GameData&&, std::unique_ptr<Scene>, IntroSeam = {}) = delete;  // holds a reference to the data

    // Map after the intro: test seam per pass (scene/script_map.h), empty in the game.
    void set_map_seam(PassSeam seam, SearchSeam search = {}) {
        map_seam_ = std::move(seam);
        search_seam_ = std::move(search);
    }
    // -godmode for every map of this flow (game/field_stage.h).
    void set_god_mode(bool on);
    bool god_mode() const { return god_mode_; }
    void set_max_damage(bool on);
    void set_spell_target_width(int width) { spell_target_width_ = width; }
    int spell_target_width() const { return spell_target_width_; }
    bool max_damage() const { return max_damage_; }
    void set_walk_through_walls(bool on);
    bool walk_through_walls() const { return walk_through_walls_; }
    // Input-only slot files cannot replay an outside change to the run.
    void require_memory_slot() { memory_only_ = true; }
    void step(std::uint16_t buttons);
    // What the running scene and the ones left before have reported (Scene::report); diagnostics only, not part of a
    // snapshot.
    SceneReport report() const;
    const Scene& scene() const { return *scene_; }
    // Teleporter: the run goes on in this scene. Its inputs no longer lead there from the start, so saving a slot to a
    // file is off until the run is replayed or loaded from before.
    void teleport(std::unique_ptr<Scene> next) {
        enter(std::move(next));
        require_memory_slot();
    }
    bool can_use_party_cheat() const;
    bool use_party_cheat(PartyCheat cheat);
    bool set_alchemy_place(std::size_t place, int choice);
    // Work memory of the map being played, empty elsewhere.
    span<const std::uint8_t> field_wram() const;
    bool memory_only() const { return memory_only_; }
    // Logic frames since the start of the flow.
    std::size_t ticks() const { return inputs_.size(); }
    const std::vector<std::uint16_t>& inputs() const { return inputs_; }

    // A film runs that can be skipped: logo and title up to "Press START", the prologue up to the first map, or the
    // demo up to the logo.
    bool film_running() const;
    // Plays the running movie to its end without buttons and without real time (exactly the logic frames of the
    // original, just not shown), so up to "Press START" or up to the scene after. Returns the number of logic
    // frames, 0 without a movie. The frames are in inputs() like all others: slots and replay stay the same.
    int skip_film();

    Snapshot save() const;
    void load(const Snapshot& s);
    // The current scene from the start (state at entry).
    void restart_scene();
    // Replay from the first state with these inputs, in one go.
    void replay(const std::vector<std::uint16_t>& inputs);
    // First state of the flow: a new Flow from a copy of it replays a slot from a file without touching this flow
    // (game/game.h, spread over several passes, can be aborted).
    const Scene& origin() const { return *origin_; }

private:
    std::unique_ptr<Scene> next_scene() const;
    std::unique_ptr<Scene> after_intro(const Scene& s) const;
    std::shared_ptr<const SceneCarry> intro_carry(const Scene& s) const;
    std::unique_ptr<Scene> field_scene(const Scene& s) const;
    void enter(std::unique_ptr<Scene> next);
    void apply_cheats(Scene& scene) const;
    bool walk_through_walls_ = false;

    const GameData& data_;
    IntroSeam seam_;
    PassSeam map_seam_;
    SearchSeam search_seam_;
    std::unique_ptr<Scene> origin_;  // first state, for replay
    std::unique_ptr<Scene> scene_;
    std::unique_ptr<Scene> entry_;
    std::vector<std::uint16_t> inputs_;
    std::size_t entry_ticks_ = 0;
    bool god_mode_ = false;
    bool max_damage_ = false;
    int spell_target_width_ = 0;
    bool memory_only_ = false;
    SceneReport past_;  // scenes left
};

}  // namespace evermore::game

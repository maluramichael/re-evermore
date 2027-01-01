#pragma once
// Flow plus developer tools: keyboard to pad, pause, single frame, fast forward and speed steps, hiding layers,
// overlay, nine slots (game/dev_slots.h: in memory, also as a file with a preview picture) with a menu (Esc),
// loading from files spread over several passes, and restart of the scene. Keys: debug/debug_keys.h.
// The clock is outside: update() is told how many logic frames are due, so tests can play through the flow without
// real time.
//
// Sound (game/sound_sink.h): every logic frame drives it by one tick length, with the commands and the song of the
// scene from that frame. Every jump (start, skip, load, restart, -goto, -load) goes through Game::jumped().
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "debug/debug_keys.h"
#include "debug/overlay.h"
#include "debug/slot_menu.h"
#include "game/dev_slots.h"
#include "game/flow.h"
#include "game/input.h"
#include "game/replay.h"
#include "game/sound_sink.h"
#include "game/teleport.h"
#include "gfx/image.h"

namespace evermore::game {

struct GameSetup {
    int logic_hz = 60;
    KeyMap keys = KeyMap::defaults();
    SoundSink* sound = nullptr;          // sound, nullptr: silent; must outlive the Game
    std::filesystem::path devstate_dir;  // empty: slots only in memory
    std::string start;                   // what the flow starts with, for the slot files
    std::string rom;  // SHA1 of the loaded ROM, for the slot files (the game does not load slots of other ROMs)
    // Time per pass for replaying a slot from a file; 0: one logic frame per pass (tests).
    double replay_budget_ms = 10.0;
    // Skip logo, title build-up and intro (setting "skip intro"): the movie runs frame by frame as in the original,
    // only without real time and without picture; the title appears at "Press START", the intro ends on map 70.
    // Off: everything as in the original (tests, oracle comparison). Esc skips a running movie also with false
    // (instead of opening the slot menu).
    bool skip_intro = false;
    IntroSeam intro_seam;  // only comparison with the oracle (game/flow.h), empty in the game
    PassSeam map_seam;     // likewise (scene/script_map.h)
    SearchSeam search_seam;
    bool god_mode = false;  // -godmode: boy and dog do not die (scene/player.h)
    // Jump at the start (-goto, -load): until unmute() nothing goes to the sound, not even a logic frame.
    bool muted = false;
};

// Passes the new commands of the running scene on to the sound (Scene::sounds). After a jump (load, restart,
// replay) the existing ones count as sent, even if the new scene lies at the same address; on a change in the
// game tick the new scene starts at 0.
class SoundForward {
public:
    void sync(const Scene& s, bool jumped, const std::function<void(const SoundCommand&)>& send);

private:
    const Scene* scene_ = nullptr;
    std::size_t sent_ = 0;
};

class Game {
public:
    Game(const GameData& data, std::unique_ptr<Scene> first, GameSetup setup);
    Game(GameData&&, std::unique_ptr<Scene>, GameSetup) = delete;  // holds a reference to the data

    using GamepadReader = std::function<re::GamepadState()>;
    // Sample the optional controller once per logic step, including catch-up and fast forward.
    // The menu and slot replay take no live input for the scene.
    void update(const debug::KeyDown& keys, int due, const GamepadReader& read = {});
    // Picture from the PpuState of the scene (with hidden layers) and on top the loading display, menu, overlay or
    // the last message.
    // want_w > 256: widescreen where the scene can do it (map picture), otherwise the original picture.
    Image picture(const WideSpec& spec = {}) const;

    const Flow& flow() const { return *flow_; }
    const GameData& data() const { return data_; }
    const debug::DebugState& debug_state() const { return debug_; }
    void close_menu() { debug_.menu = false; }
    const DevSlots& slots() const { return slots_; }
    const std::string& message() const { return message_; }
    // The message is still visible (also without the overlay, about two seconds of logic ticks).
    bool message_visible() const { return message_ttl_ > 0; }
    // A slot is being replayed from a file; progress 0 to 100.
    bool loading() const { return load_ != nullptr; }
    int load_percent() const;
    void set_rates(double fps, double logic_rate) {
        fps_ = fps;
        logic_rate_ = logic_rate;
    }
    // Called before every logic frame with its frame number (test channel -keys).
    void set_before_step(std::function<void(int frame)> f) { before_step_ = std::move(f); }
    // Step of the time lapse as with + and - (one of debug::kSpeeds).
    void set_speed(int speed) { debug_.speed = speed; }
    void set_skip_intro(bool on) { setup_.skip_intro = on; }
    // Settings from the internal menu (game/menu_ui): god mode, key of the menu, overlay.
    void set_god_mode(bool on);
    void set_spell_target_width(int width) { flow_->set_spell_target_width(width); }
    void set_max_damage(bool on) { flow_->set_max_damage(on); }
    void set_walk_through_walls(bool on) { flow_->set_walk_through_walls(on); }
    void disable_cheats();
    void set_menu_key(int vk) { debug_input_.set_menu_key(vk); }
    // Keyboard keys of the pad buttons.
    const KeyMap& keys() const { return setup_.keys; }
    void set_pad_keys(Pad pad, std::vector<int> codes) { setup_.keys.set_keys(pad, std::move(codes)); }
    int menu_key() const { return debug_input_.menu_key(); }
    void set_overlay(bool on) { debug_.overlay = on; }
    // The window draws the slot menu as an overlay (ui/internal_menu), not into the picture.
    void set_external_menu(bool on) { external_menu_ = on; }
    // From the top: the run starts at its beginning again (power on, with -start the checkpoint), the menu closes.
    void restart_game();
    // Teleporter of the F10 menu: closes the menu and goes to the map with that equipment (game/teleport.h). false
    // with a message when the map or a new game cannot be built; the menu then stays open.
    bool teleport(int map, Kit kit);
    bool can_use_party_cheat() const { return !loading() && flow_->can_use_party_cheat(); }
    void use_party_cheat(PartyCheat cheat, const char* confirmation);
    void set_alchemy_place(std::size_t place, int choice);
    // Lines, preview and message of the slot menu.
    debug::SlotMenuView menu_view() const;
    // Restores the state from saved inputs (-load): like loading from the file, but in one go and without display.
    // slot 1 to 9 also keeps it in memory and selects it (F9 then loads at once), 0: none.
    void restore(const std::vector<std::uint16_t>& inputs, int slot);
    // Error message on a rejected file replay, nullptr on success.
    const char* restore_slot(const DevState& state, int slot);
    // Keep the state in memory and restore it (autopilot: entry in the middle of the route).
    Snapshot snapshot() const { return flow_->save(); }
    void load(const Snapshot& s) {
        flow_->load(s);
        jumped();
    }
    // Sound on after the jump at the start (GameSetup::muted).
    void unmute();

private:
    // Loading a slot from the file: first read the runs (reader), then replay them in a flow of its own (replay),
    // both in portions. The running flow stays untouched until the end (an abort only discards the new one).
    struct PendingLoad {
        int slot = 1;
        std::unique_ptr<Flow> flow;
        std::unique_ptr<DevStateReader> reader;  // nullptr once read
        std::optional<Replay> replay;
        DevStateMeta meta;
        Sram card;
    };

    // Esc newly pressed while a movie runs: the movie is skipped, Esc then does not belong to the menu.
    bool film_skip_requested(const debug::KeyDown& keys);
    void skip_film();
    bool apply(const debug::DebugActions& a);
    void run_steps(const debug::KeyDown& keys, int steps, const GamepadReader& read);
    bool hold_cue(const SoundSink& sound);
    std::uint16_t pad(const debug::KeyDown& keys, const GamepadReader& read);
    void save_slot();
    std::unique_ptr<Flow> replay_flow() const;
    void accept_replay(std::unique_ptr<Flow> candidate, int slot);
    void remove_slot();
    // true if the state is loaded at once (from memory); from a file the replay begins.
    bool load_slot();
    void continue_load(const debug::KeyDown& keys);
    void end_load(std::string message);
    void set_message(std::string text);
    // After every jump of the flow, the only place for it: the sound starts anew (SoundSink::reset), the commands
    // before count as sent, the song of the place starts.
    void jumped();
    // The sound if it should get something right now, otherwise nullptr.
    SoundSink* sink() const { return setup_.muted ? nullptr : setup_.sound; }
    // Song and new commands of the scene to the sound; after a jump the existing commands count as sent.
    void sync_song();
    void want_song(int want);
    void sync_sounds(bool jumped);
    debug::OverlayInfo overlay_info() const;

    const GameData& data_;
    GameSetup setup_;
    std::unique_ptr<Flow> flow_;
    debug::DebugInput debug_input_;
    bool external_menu_ = false;
    debug::DebugState debug_;
    DevSlots slots_;
    std::unique_ptr<PendingLoad> load_;
    std::unique_ptr<FieldStage> new_game_;  // the teleporter's new game, built on its first use
    std::string message_;
    int message_ttl_ = 0;         // ticks due for which the message is still visible
    bool hold_pad_ = false;       // after menu or load: note the held pad buttons at the next logic frame
    std::uint16_t held_pad_ = 0;  // these go to the game again only after release
    int song_ = -1;               // last reported to the sound (-1: none yet)
    int cue_phase_ = -1;          // PAL clock remainder, negative outside a timed cue
    SoundForward sounds_;
    bool fast_ = false;
    bool esc_down_ = false;      // Esc down in the last pass (edge)
    bool esc_consumed_ = false;  // Esc skipped a movie: the menu sees it only after release
    double fps_ = 0, logic_rate_ = 0;
    std::function<void(int frame)> before_step_;
};

}  // namespace evermore::game

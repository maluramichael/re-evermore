#pragma once
// Scene interface of the flow (engine/game/flow.h): every scene goes one step on with the buttons of one frame,
// delivers its PpuState, name and debug details, and can copy itself for snapshots.
//
// The scenes from engine/scene hold references to their data (GameData) and are therefore at most copyable, not
// assignable: a snapshot is clone() (a copy or, where the scene cannot be copied, the replay of its inputs), a
// load replaces the pointer, never an assignment.
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include "core/span.h"

#include "gfx/image.h"
#include "gfx/ppu.h"
#include "gfx/wide_layout.h"
#include "scene/field_snes.h"
#include "scene/script_map.h"
#include "scene/sound_command.h"

namespace evermore::game {

enum class SceneKind : std::uint8_t { Boot, NameEntry, LoadSelect, Intro, Demo, Field };

// Where the flow goes after this scene. Title and Retry come from the game over: restart with logo and title, or
// name entry and a new game that starts in the jungle again (scene/game_over.h). Demo: the title was left without
// START; the demo ends with Title.
enum class SceneExit : std::uint8_t { None, NameEntry, LoadSelect, Field, Title, Retry, Demo };

struct SceneInfo {
    int map = -1;   // map ($0ADB), -1 without a map
    int slot = -1;  // chosen save slot after "Yes" in the load question, otherwise -1
    bool has_camera = false;
    int camera_x = 0, camera_y = 0;
};

// What a scene leaves to the next one besides its picture (ppu(): VRAM, CGRAM, OAM, registers): on a scene
// change the original cleans nothing up, the next scene builds on the leftovers and overwrites only what it
// writes itself. SNES output and game state stay separate (docs/conventions.md).
struct SceneCarry {
    // SNES output of the last map: bank $7F (grid, stamps, LZSS ring) and streaming buffer (FieldSnes::carry).
    FieldCarry field;
    // Game state as the script VM keeps it (its memory, 128 KiB with $7E0000 at 0): variables, flags, camera,
    // slots, figure blocks, palette buffer, sound, names. What is in bank $7F there does not count; the next scene
    // takes bank $7F and buffer from field.
    std::vector<std::uint8_t> memory;
    // Map at the end of a script (intro): state, SNES output and text display as they stand (scene/script_map.h);
    // the map scene goes on with it instead of rebuilding everything from memory. Empty for title and name entry.
    std::optional<MapHandover> map;
};

// Command to the sound driver that a scene sends in frame frame (sounds, volume); songs go through song().
using evermore::SoundCommand;

// Where the rebuild has hit a limit, for autopilot and tests: stop of the script VM (from then on no script
// runs), branches without rebuild (once each) and how often god mode prevented death.
struct SceneReport {
    std::string halt;
    std::vector<std::string> gaps;
    int spared = 0;
};

class Scene {
public:
    virtual ~Scene() = default;
    Scene& operator=(const Scene&) = delete;

    virtual SceneKind kind() const = 0;
    virtual const char* name() const = 0;
    // Frame F as in the oracle (ppu.frameCount at the start of the frame, PAL).
    virtual int frame() const = 0;
    // Frame in which the next scene builds up when exit() asks for it (mostly this one).
    virtual int next_first_frame() const { return frame(); }
    // One frame on; buttons: pad bits (scene/pad.h) that were polled in the running frame.
    virtual void step(std::uint16_t buttons) = 0;
    virtual const PpuState& ppu() const = 0;
    // Widescreen (#3726): the picture with more map beside the view, spec.width map pixels wide; nullopt where the
    // scene cannot (everything but an ordinary map picture: there it stays 256x224 with a border).
    virtual std::optional<Image> wide_picture(const WideSpec& spec, std::uint8_t hidden_layers) const {
        (void)spec;
        (void)hidden_layers;
        return std::nullopt;
    }
    virtual SceneInfo info() const = 0;
    // Song running in this frame (0 = silent). Computed from the scene state, so that a loaded snapshot has the
    // matching song.
    virtual int song() const = 0;
    // All commands to the sound driver since the start of the scene, in order (the flow sends on the new ones).
    virtual evermore::span<const SoundCommand> sounds() const { return {}; }
    virtual SceneExit exit() const = 0;
    // Handover to the next scene when exit() asks for it; nullptr: nothing (power-on state).
    virtual std::shared_ptr<const SceneCarry> carry() const { return nullptr; }
    virtual std::unique_ptr<Scene> clone() const = 0;
    virtual SceneReport report() const { return {}; }

protected:
    Scene() = default;
    Scene(const Scene&) = default;
};

}  // namespace evermore::game

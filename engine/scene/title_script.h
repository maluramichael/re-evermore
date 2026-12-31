#pragma once
// Startup script commands for map 97 (title scene, $93:E48C): shared commands (script/ops.h), with the map as host
// for map objects and TitleSound as sound state. The title script never waits for frames, so wait commands continue
// immediately. Actor commands are in scene/title_script_actors.h.
#include <cstdint>
#include <vector>

#include "scene/field.h"
#include "scene/sound_command.h"
#include "script/host.h"
#include "script/vm.h"

namespace evermore {

// Title sound state: music volume $9A, signed fade step $9B (per pass), the last song requested and all driver
// commands since power on (secret-of-evermore-re docs/audio.md, "Command protocol": $04 sound effect, $16 fixed
// stereo position, $1A key off all voices, $1C key off selected voices, $28 music volume, $2A tempo, $30 sound
// parameters). Each command carries its frame in the original's timing (boot.h, sound).
struct TitleSound {
    static constexpr std::uint8_t kSfx = kSoundSfx, kKeyOffAll = kSoundKeyOffAll, kKeyOff = kSoundKeyOff;
    static constexpr std::uint8_t kVolume = kSoundVolume, kPanning = kSoundPanning, kTempo = kSoundTempo;
    static constexpr std::uint8_t kNoop = kSoundNoop, kSfxParams = kSoundSfxParams;
    std::uint8_t volume = 0;   // $9A
    std::uint8_t fade = 0;     // $9B, bit 7 = decrease
    int song = -1;             // Song from MUSIC ($8C87E0, driver numbering: song 1 = 0), -1 = none
    bool faded_out = false;    // Music faded out and stopped ($8C89B7 or $8EE563) until the next MUSIC
    std::uint8_t counter = 1;  // $9F, counter of the last command sent (port 2)
    int now = 0;               // Current frame, set by the scene
    int frame = 0;             // Frame for the next commands, set by the scene. Later than now means hold them.
    // MUSIC waits in loader $8C85E7 until the song is uploaded and started. This is the number of frames after
    // MUSIC at which following commands in the same pass run (set by the scene, 0 = immediately).
    int music_wait = 0;
    std::vector<SoundCommand> out;   // Commands already sent, in order
    std::vector<SoundCommand> held;  // Commands after a waiting MUSIC, held until their frame

    void send(std::uint8_t command, std::uint16_t param);
    // At the start of frame f, set now = f and send held commands through frame f.
    void release(int f);
    // $8C89B7, once per main loop pass: adjust volume by $9B and key off all voices at the end.
    void tick();
};

class TitleHost final : public script::ScriptHost {
public:
    TitleHost(Field& field, script::Vm& vm) : field_(field), vm_(vm) {}
    void set_object(int index, std::uint16_t target, bool immediate) override;
    int object_count() const override;
    bool object_at_target(int index) const override;
    // Commands unused by the title script stop the VM (Vm::error). Commands the script uses keep their default
    // handlers. The title scene itself (boot.cpp) handles layers ($82/$83) and disabling the display (handoff to
    // name entry, $93:E77A), so those commands continue immediately.
    void wait_frame(std::function<void()> then) override;
    void clear_window(int width, int height, std::function<void()> then) override;
    void text_box() override;
    void show_text(int id) override;
    void clear_text() override;
    void change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()> then) override;
    // Color fade $97 (shared command) goes to the scene's actors (TitleActors::color_fade).
    void color_fade(const ColorFade& f) override;
    std::function<void(const ColorFade&)> on_color_fade;

private:
    void unsupported(const char* what) const;
    Field& field_;
    script::Vm& vm_;
};

// host and sound must outlive the VM handlers. Sound commands ($30, $31, $33, $59, $86) replace the shared handlers
// so the scene can record driver commands itself.
void install_title_ops(script::Vm& vm, TitleHost& host, TitleSound& sound);

}  // namespace evermore

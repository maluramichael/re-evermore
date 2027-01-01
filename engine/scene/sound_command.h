#pragma once
// Sound driver command as sent by the game through $8C84F1: frame F (as in the oracle's port recording), command
// (port 3), parameter (ports 0 and 1). Scenes collect commands in order and the game flow passes them to audio
// (game::Scene::sounds). Songs use Scene::song or an explicit start after a command: engine/audio handles uploads
// and playback.
#include <cstdint>

namespace evermore {

// Commands (port 3) from secret-of-evermore-re docs/audio.md, "Command protocol".
constexpr std::uint8_t kSoundSfx = 0x04;        // Sound effect
constexpr std::uint8_t kSoundPanning = 0x16;    // Fixed stereo position
constexpr std::uint8_t kSoundKeyOffAll = 0x1A;  // Key off all voices
constexpr std::uint8_t kSoundKeyOff = 0x1C;     // Key off voices selected by the parameter
constexpr std::uint8_t kSoundVolume = 0x28;     // Music volume
constexpr std::uint8_t kSoundTempo = 0x2A;
constexpr std::uint8_t kSoundNoop = 0x2C;
constexpr std::uint8_t kSoundSfxParams = 0x30;  // Sound effect parameters

struct SoundCommand {
    int frame = 0;
    std::uint8_t cmd = 0, p0 = 0, p1 = 0;
    // Song the scene wanted when it sent this command, 0: not said. It tells whether the command belongs before or
    // after a change of song in the same frame; not part of the comparison with the oracle.
    int song = 0;
    // Start this song after sending the command, even when it matches the current song.
    int start_song = 0;
    bool operator==(const SoundCommand& o) const {
        return frame == o.frame && cmd == o.cmd && p0 == o.p0 && p1 == o.p1;
    }
    bool operator!=(const SoundCommand& o) const { return !(*this == o); }
};

}  // namespace evermore

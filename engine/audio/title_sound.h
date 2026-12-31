#pragma once
// Audio from power-on through the title screen to song 37, as the game sends it without input (frame 5496): commands to
// the master clock time of each command and the completion of each upload, measured against Mesen2. evermore.exe takes
// only the power-on portion of this up to frame 379 (driver and song 0, game/game_audio.cpp); from the title screen on,
// scenes send their own commands (game::Scene::sounds). This entire sequence is the reference for the tests
// (tests/test_audio_slice.cpp checks the output against the original).
#include "audio/sound.h"

namespace evermore::audio {

// All of it.
void send_title_sound(Sound& sound);
// Only the commands for frames first through last and the upload operations triggered in those frames
// (frame 0: the driver at power-on).
void send_title_frames(Sound& sound, int first, int last);

}  // namespace evermore::audio

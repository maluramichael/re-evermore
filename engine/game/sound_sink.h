#pragma once
// What the flow (game/game.h) needs from the sound. The sound has no clock of its own: it only advances with
// step(), by exactly one tick length per logic step, and commands and songs count in the running step. After a
// jump (start, skip, load, restart, -goto) reset() realigns it. Implemented by GameAudio (game/game_audio.h), in
// tests by a log. All methods are called by the logic thread, none throws in the game tick.
#include "scene/sound_command.h"

namespace evermore::game {

class SoundSink {
public:
    virtual ~SoundSink() = default;
    // New start: discard everything planned and already generated, nothing plays. power_on: the flow is at the start
    // (logo, first frame), the sound is freshly powered on and loads driver and song 0 like the original during the
    // first frames. Otherwise (jump into the middle) both are already loaded.
    virtual void reset(bool power_on) = 0;
    // Command of the scene, it goes out in the running step. c.frame is only the scene's note (frame in the
    // original's rate, for comparison with the oracle) and determines no time.
    virtual void command(const SoundCommand& c) = 0;
    // Start the requested song (0 = silence).
    virtual void song(int song) = 0;
    virtual void restart_song(int song) { this->song(song); }
    // Whether the current audio clock has yet to reach the uploaded song's start.
    virtual bool song_loading() const { return false; }
    // The logic step is done: the sound advances by one tick length. hushed (time lapse): it runs along but is not
    // audible.
    virtual void step(bool hushed) = 0;
};

}  // namespace evermore::game

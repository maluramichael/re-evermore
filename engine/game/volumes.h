#pragma once
// The player's three volumes in percent (evermore.ini [sound]). The master scales music and effects.
#include <optional>

#include "re/settings_keys.h"

namespace evermore::game {

struct Volumes {
    int master = re::settings::kVolumeDefault;
    int music = re::settings::kVolumeDefault;
    int sfx = re::settings::kVolumeDefault;

    // What the sound driver gets (audio::Driver::set_music_volume, set_effects_volume).
    int music_percent() const { return master * music / re::settings::kVolumeMax; }
    int effects_percent() const { return master * sfx / re::settings::kVolumeMax; }
};

// -mastervolume, -musicvolume, -sfxvolume: what one start overrides.
struct VolumeSwitches {
    std::optional<int> master, music, sfx;

    Volumes over(const Volumes& stored) const {
        return {master.value_or(stored.master), music.value_or(stored.music), sfx.value_or(stored.sfx)};
    }
};

}  // namespace evermore::game

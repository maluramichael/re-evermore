// Script host (script::ScriptHost) for a map: sound, map objects, frame waits, fades and screens. Text windows:
// script_map_text.cpp. Map changes: script_map_load.cpp. Flight: script_map_flight.cpp.
#include <algorithm>
#include <string>
#include <utility>

#include "core/format.h"
#include "scene/color_cycles.h"
#include "scene/script_map.h"
#include "scene/script_spell.h"
#include "script/ops.h"

namespace evermore {

using script::kApuCounter;
using script::kVolumeStep;
using script::u16;

namespace {

constexpr std::uint32_t kSongTable = 0x8C87E0;  // $8C:87E0: song per script value ($8CDABF), negative = none
constexpr std::uint16_t kSoundHandle = 0x243B;  // Parameter for command $30 before every sound ($8CDA90)
constexpr std::uint16_t kLastSound = 0x0E51;
constexpr std::uint32_t kSoundTable = 0x8C8700;  // Word per sound number (byte offset), negative = none

}  // namespace

void ScriptMap::music(std::uint8_t id) {
    // $8CDABF: commands $1A, $2A ($A0) and $2C, then $8C85E7 starts the song even if its number is unchanged.
    // The driver restarts its count after upload. After $02 and $06 the counter is 3.
    send_apu(0x1A, 0x0000);
    send_apu(0x2A, 0x00A0);
    send_apu(0x2C, 0x0000);
    const std::uint32_t t = kSongTable + id;
    const int song = vm_.rom16(t);
    if (!(song & 0x8000)) {
        vm_.w16(kSong, u16(song + 1));
        apu_.back().start_song = song + 1;
    }
    vm_.mem[kApuCounter] = 3;  // ponytail: song 0 (without $06) does not occur in the slice
    // Upload does not consume any script passes. Game holds the displayed frame for timed cues while audio loads.
}

void ScriptMap::send_apu(std::uint8_t cmd, std::uint16_t param) {
    // $8C84F1: counter $9F advances once per command and skips 0 (port 2). The original waits for the driver to
    // acknowledge the previous command first.
    std::uint8_t& counter = vm_.mem[kApuCounter];
    counter = static_cast<std::uint8_t>(counter + 1);
    if (counter == 0) counter = 1;
    apu_.push_back({frame_, cmd, static_cast<std::uint8_t>(param), static_cast<std::uint8_t>(param >> 8), song()});
}

void ScriptMap::sound(std::uint8_t id) {
    // $8CDA90: command $30 with $243B first (then clear it to 0). If the word at $8C:8700 + number is nonnegative,
    // send it with command $04 ($8C8662, also copy the low byte to $0E51).
    send_apu(0x30, vm_.r16(kSoundHandle));
    vm_.w16(kSoundHandle, 0);
    const std::uint32_t t = kSoundTable + id;
    const std::uint16_t v = vm_.rom16(t);
    if (v & 0x8000) return;
    play_sound(v);
}

void ScriptMap::play_sound(std::uint16_t command) {
    vm_.mem[kLastSound] = static_cast<std::uint8_t>(command);  // $8C8662
    send_apu(0x04, command);
}

void ScriptMap::music_volume(std::uint8_t volume) {
    vm_.w16(script::kMusicVolume, volume);  // $8CE683 also clears the fade step in $9B.
    send_apu(0x28, volume);
}

void ScriptMap::music_tempo(std::uint16_t tempo) {
    send_apu(0x2A, tempo);
}

void ScriptMap::volume_fade(bool in) {
    // $8CE088 / $8CE075: set step $9B to +16 or -16, then step immediately ($8C89B7, otherwise once per pass).
    vm_.mem[kVolumeStep] = in ? 0x10 : 0xF0;
    volume_step();
}

void ScriptMap::volume_step() {
    // $8C89B7: adjust music volume $9A by $9B and send command $28. At the upper limit, stop at $FF. At the lower
    // limit, send commands $1A and $1C, then put the counter from $8C84F1 in $9A and send it with $1C in the high
    // byte.
    std::uint8_t& step = vm_.mem[kVolumeStep];
    std::uint8_t& volume = vm_.mem[script::kMusicVolume];
    if (step == 0) return;
    const int sum = volume + step;
    if (!(step & 0x80)) {
        volume = static_cast<std::uint8_t>(sum > 0xFF ? 0xFF : sum);
        if (sum > 0xFF) step = 0;
        return send_apu(0x28, volume);
    }
    if (sum > 0xFF) {
        volume = static_cast<std::uint8_t>(sum);
        return send_apu(0x28, volume);
    }
    step = 0;
    send_apu(0x1A, 0x0000);
    send_apu(0x1C, 0x8000);
    volume = vm_.mem[kApuCounter];
    send_apu(0x28, u16(0x1C00 | volume));
}

// field_ is set by load_map. change_map checks it first.
// NOLINTBEGIN(bugprone-unchecked-optional-access)
void ScriptMap::set_object(int index, std::uint16_t target, bool immediate) {
    field_->set_object(index, target, immediate);
}

void ScriptMap::set_tile_animation(int group, std::uint16_t start, std::uint16_t end) {
    field_->set_tile_animation(group, start, end);
}

int ScriptMap::object_count() const {
    return static_cast<int>(field_->objects.size());
}

bool ScriptMap::object_at_target(int index) const {
    const auto& o = field_->objects[static_cast<std::size_t>(index)];
    return o.state == o.target;
}
// NOLINTEND(bugprone-unchecked-optional-access)

void ScriptMap::screen_off(std::function<void()> then) {
    // $8085D8: wait one frame, $0106 = $8F, wait one frame, $72 = 0.
    waits_.push_back({true, [this] { vm_.mem[script::kBrightness] = 0x8F; }});
    waits_.push_back({true, [then] { then(); }});
    vm_.suspend();
}

void ScriptMap::camera_placed() {
    // $9094B0 with $90937E/$9093AF: rebuild the tilemaps for the current layer positions.
    sync_field_camera();
    out_.map().set_window_mirror(out_.text().mirror_rows());
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the map is loaded.
    out_.map().fill(*field_);
}

void ScriptMap::wait_frame(std::function<void()> then) {
    wait_frames(1, true, then);
}

void ScriptMap::color_fade(const ColorFade& f) {
    // Copy from the palette buffer (Field::palette, $7E6187) to the visible colors. After that, color cycles update
    // only their own entries.
    for (int i = 0; i < f.count; ++i) {
        const auto n = static_cast<std::size_t>((f.first + i) & 0xFF);
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access): load_map sets field_, checked by change_map.
        field_->colors[n] = script::fade_color(field_->palette[n], f);
    }
    // The actor engine computes OBJ colors from its part of the palette buffer.
    if (f.first + f.count > ObjPaletteSnes::kFirstColor) {
        ColorFade obj = f;
        obj.first = std::max(f.first, ObjPaletteSnes::kFirstColor);
        obj.count = f.first + f.count - obj.first;
        actors_.color_fade(vm_, obj);
    }
    // $8CE8B2 spends an extra video frame copying the full field palette. In the PAL inn trace the main
    // loop counter advances once per two frames during both $97 loops ($93DC32 and $93DC59).
    constexpr int kFirstFieldColor = 16, kFieldPaletteColors = 256 - kFirstFieldColor;
    if (f.first == kFirstFieldColor && f.count == kFieldPaletteColors) wait_frame({});
}

void ScriptMap::cycle_colors(const ColorCycle& c) {
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): the map is loaded.
    start_color_cycle(vm_, actors_, *field_, c);
}

void ScriptMap::cast_spell(const SpellCast& c) {
    if (cast_script_spell(vm_, c)) return;
    // The script goes on without a spell that is not built.
    actors().note(evermore::format("spell ${:02X} cast by a script ($8CD4B8)", c.spell));
}

void ScriptMap::set_layers(std::array<std::uint8_t, 4> v) {
    out_.layers = v;
}

}  // namespace evermore

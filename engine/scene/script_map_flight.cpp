// Escape pod flight ($99, $8CEA70 -> $80BC00) on the scripted map: startup, one pass per frame (scene/flight,
// output in scene/flight_snes), and return to the map.
//
// As with other loading, the engine omits the processing time. The original takes 147 frames with the display
// disabled to load the song, map and graphics. Here the first pass begins on the next frame.
//
// Only type 4 is implemented. The other types called by scripts (21 on map 54, 22 on map 58) fly the controlled
// aircraft from an input list ($80CB1C) in a separate loop ($80C961). For these types the screen stays dark, the
// usual flight return runs, and the script resumes.
#include <string>

#include "core/log_line.h"
#include "scene/hud.h"
#include "scene/script_map.h"
#include "script/main_loop.h"
#include "script/text_box.h"

namespace evermore {
namespace {

// Command arguments in WRAM ($8CEA70) and the escape pod flight type.
constexpr std::uint16_t kFlightKind = 0x0E72, kFlightProgress = 0x0E74, kFlightPoints = 0x0E76, kFlightHeading = 0x0E7A;
constexpr std::uint16_t kEscapePod = 4;
// $80BDDE: song $26 through $8C85E7. $0E4D holds the number + 1.
constexpr int kFlightSong = 0x26 + 1;
// Other persistent flight state: select the pod's aircraft ($80BF40) and clear the landing site ($80BE04).
constexpr std::uint16_t kPodChosen = 0x246B, kLandingSpot = 0x237D;

}  // namespace

void ScriptMap::mode7_flight() {
    const std::uint16_t kind = vm_.r16(kFlightKind);
    if (!flight_data_) return vm_.fail("$99: Flug ohne Flugdaten ($80BC00)");
    if (kind != kEscapePod) {
        const std::string what = "Flug der Art " + std::to_string(kind) + " ohne Nachbau ($80BC00)";
        log_line(what);
        actors_.figure_pass().note(what);
        // State at the end of the input list ($80CC64): counter 0. Type, selected aircraft ($80BEE5) and song
        // persist.
        vm_.w16(kFlightProgress, 0);
        vm_.w16(kLandingSpot, 0xFFFF);
        return leave_flight();
    }
    // $80BDD4-$80BDEB: volume 0, then $8C85E7 loads the song (voices off, and the game flow starts it via song()).
    send_apu(kSoundVolume, 0x0000);
    send_apu(kSoundKeyOff, 0x8080);
    send_apu(kSoundKeyOffAll, 0x0000);
    vm_.w16(kSong, kFlightSong);
    vm_.mem[script::kApuCounter] = 3;  // As after every song upload (ScriptMap::music)
    send_apu(kSoundVolume, 0x0000);
    if (before_figures) before_figures(vm_);
    const FlightPath path{vm_.mem[kFlightPoints], vm_.mem[kFlightPoints + 1], vm_.mem[kFlightPoints + 2],
                          vm_.mem[kFlightPoints + 3], vm_.r16(kFlightHeading)};
    flight_.emplace(*flight_data_, rom_, path);
    flight_out_.emplace(*flight_data_, shown_, out_.figures().sprites(), vm_.r16(script::kNmiCount));
    vm_.w16(kPodChosen, 1);
    vm_.w16(kLandingSpot, 0xFFFF);
    vm_.mem[script::kBrightness] = 0;
    vm_.suspend();
}

void ScriptMap::flight_frame() {
    // NOLINTBEGIN(bugprone-unchecked-optional-access): only called with flight_ set, together with flight_out_.
    const std::optional<FlightSounds> sounds = flight_->step(vm_.r16(script::kNmiCount));
    if (!sounds) return leave_flight();
    send_apu(kSoundVolume, sounds->volume);
    send_apu(kSoundNoop, sounds->tone);
    vm_.mem[script::kBrightness] = flight_->brightness();
    flight_out_->draw(*flight_, out_.figures().sprites());
    // NOLINTEND(bugprone-unchecked-optional-access)
}

void ScriptMap::leave_flight() {
    if (flight_) {                // Empty when the flight type has no implementation
        vm_.w16(kFlightKind, 0);  // $80C50C
        vm_.w16(kFlightProgress, script::u16(0x100 + flight_->progress()));
    }
    flight_.reset();
    flight_out_.reset();
    // $80BC26-$80BC79: disable display. Then $8CEAB5: $8085D8, $8EE08B, one frame, $8CAED7, $8F87D4.
    vm_.mem[script::kBrightness] = script::kForcedBlank;
    actors_.reset_palettes(vm_);  // $90CBCD, including the map's color cycles
    // NOLINTNEXTLINE(bugprone-unchecked-optional-access): a map with a player character has field_.
    field_->cycles = {};
    out_.return_from_flight(vm_.r16(script::kWindowStyleOption));
    screen_off([this] {
        reset_hud(vm_.mem);  // $8EE08B -> $8F86E6
        wait_frames(1, true, [this] {
            script::reset_text_windows(vm_);  // $8CAED7
            restore_after_flight(0);
        });
    });
}

void ScriptMap::restore_after_flight(int box) {
    // $8F87D4: wait one frame per box (boy, then dog), then $808E99.
    for (; box < 2; ++box) {
        const Field::Hud hud = rebuilt_hud_box(vm_.mem, box);
        if (!hud.on) continue;
        out_.put_hud_frame(hud);
        return wait_frames(1, true, [this, box] { restore_after_flight(box + 1); });
    }
    for (int i = 0; i < 2; ++i)
        if (const Field::Hud hud = rebuilt_hud_box(vm_.mem, i); hud.on) out_.put_hud_hp(hud);
    mark_hud_drawn(vm_.mem);
    out_.figures().full_init();
}

}  // namespace evermore

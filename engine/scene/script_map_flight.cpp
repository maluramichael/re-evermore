// Mode-7-Flug der Fluchtkapsel ($99, $8CEA70) auf der Karte mit Skripten.
//
// Ersatz ohne Nachbau: $80BC00 ist eine eigene Schleife mit eigener Karte (Blöcke aus Bank $C6), Perspektive,
// Flugbahn und Figuren, und davon baut die Engine noch nichts nach (docs/plan.md, S9). Gleich dem Original sind die
// Argumente ab $0E72, das Fluglied und die Dauer des sichtbaren Flugs; das Bild bleibt schwarz. Die Prüfpunkte 102
// bis 104 sind deshalb offen. Ebenfalls nicht nachgebaut: die Tonbefehle von $80BC7A (Lautstärke $28 vor und nach dem
// Lied, nur $0E4D wird gesetzt) und das Ende von $8CEA70 ($8EE08B, $8CAED7, $8F87D4, $808E99), das nach dem Flug
// Grafik und HUD der Karte neu aufbaut; die Engine hat beides nie verlassen und lädt gleich darauf Karte 56.
#include "scene/script_map.h"
#include "script/main_loop.h"

namespace evermore {
namespace {

// $80BDDE: Lied $26 über $8C85E7, $0E4D ist die Nummer + 1.
constexpr int kFlightSong = 0x26 + 1;
// Sichtbarer Flug im Orakel: Bild 24337 (Helligkeit 1) bis 24845 (Ende der Ausblende). Davor baut das Original den
// Flug bei abgeschaltetem Bild auf; diese Ladezeit baut die Engine nicht nach (docs/plan.md, verlorene Takte).
constexpr int kFlightFrames = 24846 - 24337;

}  // namespace

void ScriptMap::mode7_flight() {
    vm_.w16(kSong, kFlightSong);
    vm_.mem[script::kApuCounter] = 3;  // wie nach jedem Hochladen eines Lieds (ScriptMap::music)
    vm_.mem[script::kBrightness] = script::kForcedBlank | script::kFullBrightness;  // das Ende $8085D8 lässt es so
    wait_frames(kFlightFrames, true, {});
    flight_until_ = frame_ + kFlightFrames;  // die Stage meldet den Ersatz im Log und im Bild
}

}  // namespace evermore

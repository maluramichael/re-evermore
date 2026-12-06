#pragma once
// Befehle des Startskripts von Karte 97 (Titelszene, $93:E48C), die außerhalb der Skript-VM wirken: Blende, Kamera
// auf das Ziel setzen, Musik und Lautstärke, Figuren. Sie arbeiten nur auf Spielzustand (Speicher der VM,
// TitleSound).
//
// Figurenbefehle ($2A, $43, $78, $97, $9B, $B5, $BA, $C0) brauchen die Figuren-Engine (engine/sprite). Bis dahin
// lesen sie ihre Operanden wie das Original, damit Ablauf und Zufallsfolge stimmen, und tun sonst nichts.
#include <cstdint>
#include <vector>

#include "scene/field.h"
#include "script/host.h"
#include "script/vm.h"

namespace evermore {

// Befehl an den Tontreiber wie $8C84F1 ihn schickt: Kommando und Parameter (secret-of-evermore-re docs/audio.md,
// "Command protocol": $04 Klang, $16 feste Stereolage, $1A alle Stimmen aus, $1C Stimmen aus nach Parameter, $28
// Musiklautstärke, $2A Tempo, $30 Klangparameter).
struct SoundCommand {
    std::uint8_t command = 0;
    std::uint16_t param = 0;
    bool operator==(const SoundCommand&) const = default;
};

// Ton der Titelszene als Zustand: Musiklautstärke $9A, Blendschritt $9B (je Durchlauf, mit Vorzeichen), das zuletzt
// verlangte Lied und die Befehle des laufenden Takts in ihrer Reihenfolge. Bis engine/audio Befehle annimmt, hält die
// Szene sie hier fest.
struct TitleSound {
    static constexpr std::uint8_t kSfx = 0x04, kKeyOffAll = 0x1A, kKeyOff = 0x1C, kVolume = 0x28;
    static constexpr std::uint8_t kPanning = 0x16, kTempo = 0x2A, kNoop = 0x2C, kSfxParams = 0x30;
    std::uint8_t volume = 0;  // $9A
    std::uint8_t fade = 0;    // $9B, Bit 7 = leiser
    int song = -1;            // Lied aus MUSIC ($8C87E0, wie der Treiber zählt: Lied 1 = 0), -1 = keins
    bool faded_out = false;   // Musik ausgeblendet und abgeschaltet ($8C89B7 oder $8EE563), bis zum nächsten MUSIC
    std::vector<SoundCommand> out;

    void send(std::uint8_t command, std::uint16_t param);
    // $8C89B7, einmal je Durchlauf der Hauptschleife: Lautstärke um $9B weiter, am Ende alle Stimmen aus.
    void tick();
};

// field: Kartenobjekte für $5C und WAIT_DEST; field und sound müssen länger leben als die VM-Handler.
void install_title_ops(script::Vm& vm, Field& field, TitleSound& sound);

}  // namespace evermore

#pragma once
#include <cstdint>

namespace evermore {

// Was die Figuren in einem Bild an Ablauf auslösen; Skripte startet die Szene ($8CD241, $8CD232).
struct FieldEvent {
    enum class Kind : std::uint8_t {
        Step,     // Trittauslöser unter der Spielerfigur ($8FAC62)
        Button,   // B vor einer Zelle mit Bit 15 ($8FAC35)
        Talk,     // B vor einer Figur mit +$68 Bit 6 ($8FAB9E, $8CD232)
        Ring,     // Y bzw. X: Ringmenü des Jungen bzw. des Hundes ($05A7, $05A9)
        Struck,   // Treffer-Skript der Figur ($8FC1B0, $8CD232)
        Death,    // Todesskript der Figur ($9084D7, $8CD232)
        Removed,  // ein besiegtes Monster geht aus der Kette ($8FB28F)
        HudHp,    // die HP der Figur haben sich geändert ($8F911A)
        Down,     // Junge oder Hund ist gefallen: Palette der Figur neu ($90CDFF)
    };
    Kind kind = Kind::Step;
    std::uint16_t script = 0;  // Skriptnummer (Auslöserliste bzw. +$66), bei Talk/Ring die Figur
    std::uint16_t actor = 0;   // auslösende bzw. betroffene Figur (WRAM-Platz)
};

}  // namespace evermore

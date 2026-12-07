#pragma once
// WRAM-Adressen des Figurendurchlaufs (Bank $7E), die mehrere Teile lesen oder schreiben: Steuerung, Spuren, Hund,
// Gegner und die Zufallszüge vor den Figuren.
#include <cstdint>

namespace evermore::figure_ram {

// $8FCBB3: +$10 und +$12 der Figur in Arbeit, wie sie vor ihrer Steuerung standen.
inline constexpr std::uint16_t kOldState = 0x0EB8, kOldFlags = 0x0EBA;

// Schnüffelpunkt des Hundes ($8FDC7A setzt ihn, $8FD0A1 geht hin): Lage, Ebene, gesetzt, Byteversatz seiner Zelle.
inline constexpr std::uint16_t kSniffX = 0x1455, kSniffY = 0x1457, kSniffLevel = 0x1459, kSniffSet = 0x145B,
                               kSniffCell = 0x145D;
inline constexpr std::uint16_t kDogToSniff = 9;  // +$78 des Hundes: auf dem Weg dorthin

}  // namespace evermore::figure_ram

#pragma once
// WRAM-Adressen des Figurendurchlaufs (Bank $7E), die mehrere Teile lesen oder schreiben: Steuerung, Spuren, Hund,
// Gegner und die Zufallszüge vor den Figuren.
#include <cstddef>
#include <cstdint>

#include "core/bytes.h"
#include "sprite/actor_word.h"

namespace evermore::figure_ram {

inline constexpr std::size_t kChainHead = 0x3DDF;  // Zeichenkette, weiter über +$5E
inline constexpr std::size_t kMaxActors = 256;     // Schutz gegen eine kaputte Kette im Abbild

// Steht address in der Kette ab $3DDF? Eine Kette ohne Ende meldet der Durchlauf als Fehler; hier zählt sie als nein.
inline bool in_chain(Bytes wram, std::uint16_t address) {
    std::size_t n = 0;
    for (std::uint16_t e = read_u16(wram, kChainHead); e != 0 && ++n <= kMaxActors;
         e = read_u16(wram, e + static_cast<std::size_t>(ActorWord::Next)))
        if (e == address) return true;
    return false;
}

// $8FCBB3: +$10 und +$12 der Figur in Arbeit, wie sie vor ihrer Steuerung standen.
inline constexpr std::uint16_t kOldState = 0x0EB8, kOldFlags = 0x0EBA;

// DP $4E: zuletzt benutzter Steuerblock. Die Leerlaufschleife ($8F97C8) und die Lenkung schreiben ihn; ein Gegner
// ohne eigenen Block läuft auf dem Heimweg auf das Ziel dieses Blocks zu ($8FDAAD).
inline constexpr std::uint16_t kDpControl = 0x004E;

// Schnüffelpunkt des Hundes ($8FDC7A setzt ihn, $8FD0A1 geht hin): Lage, Ebene, gesetzt, Byteversatz seiner Zelle.
inline constexpr std::uint16_t kSniffX = 0x1455, kSniffY = 0x1457, kSniffLevel = 0x1459, kSniffSet = 0x145B,
                               kSniffCell = 0x145D;
inline constexpr std::uint16_t kDogToSniff = 9;  // +$78 des Hundes: auf dem Weg dorthin

}  // namespace evermore::figure_ram

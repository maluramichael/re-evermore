#pragma once
// Figurenblock im WRAM (174 Byte je Figur, Junge ab $7E4E89, Hund ab $7E4F37; secret-of-evermore-re
// docs/sprites.md "Entity block"): die Versätze an einer Stelle, für das Lesen aus Abzügen (actor.cpp) und die
// Animations-VM (anim.cpp). Nur engine/sprite kennt sie; Szenen benutzen Actor und ActorBlock.
#include <cstddef>
#include <cstdint>
#include <span>

#include "core/bytes.h"

namespace evermore::actor_field {

constexpr std::size_t kSize = 0xAE;        // $7E4F37 - $7E4E89
constexpr std::size_t kAnimCursor = 0x00;  // Wort, Bank in +$02
constexpr std::size_t kAnimBank = 0x02;
constexpr std::size_t kAnimLoop = 0x03;                // Schleifenmarke (Wort)
constexpr std::size_t kAnimWait = 0x05;                // Wartezähler
constexpr std::size_t kBody = 0x06, kBodyBank = 0x08;  // Metasprite oben (24 Bit)
constexpr std::size_t kFeet = 0x09;                    // Metasprite unten (24 Bit)
constexpr std::size_t kAttributes = 0x0C;              // Palette, Spiegelung, Maskenerweiterung
constexpr std::size_t kAnimTicks = 0x0E;
constexpr std::size_t kState = 0x10;  // Bit 0, 6, 10 (siehe anim.cpp, actor.cpp)
constexpr std::size_t kFlags = 0x12;  // Bit 8/9 Schleife, Bit 14/15 Ebene ausblenden
constexpr std::size_t kState14 = 0x14;
constexpr std::size_t kSpeed = 0x16;
constexpr std::size_t kLevel = 0x18;  // Bits 4-5
constexpr std::size_t kX = 0x1A, kY = 0x1C, kHeight = 0x1E, kHeight2 = 0x20;
constexpr std::size_t kFacing = 0x22;
constexpr std::size_t kEnded = 0x2A;
constexpr std::size_t kDirection = 0x2E;
constexpr std::size_t kVisibility = 0x3C;  // Bits 8-11 ($8 = unsichtbar), 4-5 Ebene, 12 Priorität
constexpr std::size_t kField42 = 0x42, kField44 = 0x44;
constexpr std::size_t kNext = 0x5E;  // nächste Figur der Kette
constexpr std::size_t kField68 = 0x68, kField76 = 0x76;
constexpr std::size_t kPartner = 0x80;
constexpr std::size_t kDrawKind = 0x82;  // 0 zeichnen, 2 nur Lage, 4 eigene Routine
constexpr std::size_t kScriptCall = 0x88, kScriptArg = 0x8A;

// Ungeprüftes Lesen im Spiel-Takt: die Aufrufer haben die Länge beim Einstieg geprüft.
inline std::uint16_t get16(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] | b[at + 1] << 8);
}
inline std::uint32_t get24(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint32_t>(get16(b, at) | b[at + 2] << 16);
}

}  // namespace evermore::actor_field

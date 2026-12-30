#pragma once
// Byteversätze des Figurenblocks für das Lesen aus Abzügen (actor.cpp) und die Animations-VM (anim.cpp): die Wörter
// kommen aus ActorWord (actor_word.h), dazu die einzelnen Bytes. Nur engine/sprite kennt diese Namen; Szenen
// benutzen Actor und ActorBlock.
#include <cstddef>

#include "sprite/actor_word.h"

namespace evermore::actor_field {

constexpr std::size_t at(ActorWord w) {
    return static_cast<std::size_t>(w);
}

constexpr std::size_t kSize = 0xAE;  // $7E4F37 - $7E4E89
constexpr std::size_t kAnimCursor = at(ActorWord::AnimCursor);
constexpr std::size_t kAnimBank = 0x02;
constexpr std::size_t kAnimLoop = at(ActorWord::AnimLoop);
constexpr std::size_t kAnimWait = 0x05;  // Wartezähler (Byte)
constexpr std::size_t kBody = at(ActorWord::Body), kBodyBank = 0x08;
constexpr std::size_t kFeet = 0x09;  // Metasprite unten (24 Bit)
constexpr std::size_t kAttributes = at(ActorWord::Attributes);
constexpr std::size_t kPaletteRow = at(ActorWord::Palette);  // +$74 Zeile jetzt, +$75 die eigene (Bytes)
constexpr std::size_t kAnimTicks = at(ActorWord::AnimTicks);
constexpr std::size_t kState = at(ActorWord::State);
constexpr std::size_t kFlags = at(ActorWord::Flags);
constexpr std::size_t kState14 = at(ActorWord::Flags14);
constexpr std::size_t kSpeed = at(ActorWord::Speed);
constexpr std::size_t kLevel = at(ActorWord::Level);
constexpr std::size_t kX = at(ActorWord::X), kY = at(ActorWord::Y);
constexpr std::size_t kHeight = at(ActorWord::Height), kHeight2 = at(ActorWord::Height2);
constexpr std::size_t kFacing = at(ActorWord::Facing);
constexpr std::size_t kEnded = at(ActorWord::Hp);  // 0: die Figur ist am Ende ($53, $4F)
constexpr std::size_t kDirection = at(ActorWord::Charge);
constexpr std::size_t kVisibility = at(ActorWord::CellAttr);
constexpr std::size_t kField42 = at(ActorWord::Field42), kField44 = at(ActorWord::Field44);
constexpr std::size_t kNext = at(ActorWord::Next);
constexpr std::size_t kField68 = at(ActorWord::Talk), kField76 = at(ActorWord::Field76);
constexpr std::size_t kPartner = at(ActorWord::Partner);
constexpr std::size_t kDrawKind = at(ActorWord::DrawKind), kSegments = at(ActorWord::Segments);
constexpr std::size_t kScriptCall = at(ActorWord::ScriptCall), kScriptArg = at(ActorWord::ScriptArg);

}  // namespace evermore::actor_field

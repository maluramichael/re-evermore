#pragma once
// Byte offsets in an actor block for reading dumps (actor.cpp) and the animation VM (anim.cpp): the words
// come from ActorWord (actor_word.h), with individual bytes defined here. Only engine/sprite knows these names.
// Scenes use Actor and ActorBlock.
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
constexpr std::size_t kAnimWait = 0x05;  // wait counter (byte)
constexpr std::size_t kBody = at(ActorWord::Body), kBodyBank = 0x08;
constexpr std::size_t kFeet = 0x09;  // lower metasprite (24 bits)
constexpr std::size_t kAttributes = at(ActorWord::Attributes);
constexpr std::size_t kPaletteRow = at(ActorWord::Palette);  // +$74 current row, +$75 own row (bytes)
constexpr std::size_t kAnimTicks = at(ActorWord::AnimTicks);
constexpr std::size_t kState = at(ActorWord::State);
constexpr std::size_t kFlags = at(ActorWord::Flags);
constexpr std::size_t kState14 = at(ActorWord::Flags14);
constexpr std::size_t kSpeed = at(ActorWord::Speed);
constexpr std::size_t kLevel = at(ActorWord::Level);
constexpr std::size_t kX = at(ActorWord::X), kY = at(ActorWord::Y);
constexpr std::size_t kHeight = at(ActorWord::Height), kHeight2 = at(ActorWord::Height2);
constexpr std::size_t kFacing = at(ActorWord::Facing);
constexpr std::size_t kEnded = at(ActorWord::Hp);  // 0 means the actor has ended ($53, $4F)
constexpr std::size_t kDirection = at(ActorWord::Charge);
constexpr std::size_t kVisibility = at(ActorWord::CellAttr);
constexpr std::size_t kField42 = at(ActorWord::Field42), kField44 = at(ActorWord::Field44);
constexpr std::size_t kNext = at(ActorWord::Next);
constexpr std::size_t kField68 = at(ActorWord::Talk), kField76 = at(ActorWord::Field76);
constexpr std::size_t kPartner = at(ActorWord::Partner);
constexpr std::size_t kDrawKind = at(ActorWord::DrawKind), kSegments = at(ActorWord::Segments);
constexpr std::size_t kScriptCall = at(ActorWord::ScriptCall), kScriptArg = at(ActorWord::ScriptArg);

}  // namespace evermore::actor_field

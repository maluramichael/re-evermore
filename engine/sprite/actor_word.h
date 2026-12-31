#pragma once
// Words in the actor block in WRAM (174 bytes per actor, boy at $7E4E89, dog at $7E4F37, slots before $4E89 are $8E
// bytes long, see secret-of-evermore-re docs/sprites.md "Entity block" and docs/movement.md). This is the only source
// of offsets: the animation VM and dump reader (actor_fields.h), as well as control and movement (scene/player), use
// them through ActorBlock::get/set.
#include <cstdint>

namespace evermore {

enum class ActorWord : std::uint8_t {
    AnimCursor = 0x00,  // animation script pointer, bank in byte +$02
    AnimLoop = 0x03,    // loop marker
    Body = 0x06,        // upper metasprite (24 bits, bank in byte +$08)
    Attributes = 0x0C,  // palette, mirroring, mask extension
    AnimTicks = 0x0E,
    State = 0x10,
    Flags = 0x12,  // bits 8/9 loop, bits 14/15 hide level; movement: bit 0 hit, bit 1 dodged
    Flags14 = 0x14,
    Speed = 0x16,  // animation speed ($4D), bit 0 without dodging
    Level = 0x18,  // Bits 4-5
    X = 0x1A,
    Y = 0x1C,
    Height = 0x1E,
    Height2 = 0x20,
    Facing = 0x22,  // direction * 2 (0 up, 4 right, 8 down, 12 left)
    Target = 0x24,  // actor target, initialized from $2533 ($8FB100)
    HomeX = 0x26,   // home position: $23DF/$23E1 or position at creation
    HomeY = 0x28,
    Hp = 0x2A,
    Field2C = 0x2C,
    Charge = 0x2E,  // charge up to $0400 (the animation VM clears it with $4E and $52)
    Timer = 0x36,
    Timer2 = 0x38,
    Cell = 0x3A,      // byte offset of the cell in the grid
    CellAttr = 0x3C,  // cell collision word. Bits 8-11 and 12 control display visibility.
    Refs = 0x3E,      // number of scripts holding the actor
    Leash = 0x40,     // enemy's maximum distance from home ($8FDA51), 0 = unlimited
    Field42 = 0x42,
    Field44 = 0x44,
    Next = 0x5E,  // next actor in the chain
    Stats = 0x60,
    CellPos = 0x62,
    MaxStep = 0x64,
    NpcScript = 0x66,  // SET_NPC_SCRIPT: second word (script number)
    Talk = 0x68,       // bit 6: can be talked to; bit 9 for $53
    Attached1 = 0x6A,
    Attached2 = 0x6C,
    HudSprite = 0x6E,  // HUD actor's metasprite, bank in word +$70
    HudSpriteBank = 0x70,
    Palette = 0x74,  // actor palette word ($90CD19)
    Field76 = 0x76,
    Behaviour = 0x78,       // enemy and companion behavior state
    BehaviourUntil = 0x7A,  // when that state ends, in frame ticks ($0B19)
    Partner = 0x80,
    DrawKind = 0x82,  // 0: its own picture, 2: only its place, 4: its segments
    Segments = 0x86,  // slot of its segments (sprite/segments.h), 0 = none
    ScriptCall = 0x88,
    ScriptArg = 0x8A,
    Spawner = 0x8C,  // entry of the spawner list that made the figure, 0 = none; such a figure joins the chain at once
                     // ($8FC41E)
    HudSlot = 0x8E,
    Attached3 = 0x98,
    LastDamage = 0xAA,  // boy and dog: last damage ($8FC1F5)
    Revive = 0xAC,      // boy and dog: nonzero means the actor revives at next death ($9084EB)
};

}  // namespace evermore

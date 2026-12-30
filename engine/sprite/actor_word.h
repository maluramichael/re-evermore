#pragma once
// Wörter des Figurenblocks im WRAM (174 Byte je Figur, Junge ab $7E4E89, Hund ab $7E4F37, Plätze vor $4E89 sind $8E
// Byte lang; secret-of-evermore-re docs/sprites.md "Entity block" und docs/movement.md). Die einzige Stelle der
// Versätze: Animations-VM und Lesen aus Abzügen (actor_fields.h) wie Steuerung und Bewegung (scene/player) benutzen
// sie über ActorBlock::get/set.
#include <cstdint>

namespace evermore {

enum class ActorWord : std::uint8_t {
    AnimCursor = 0x00,  // Zeiger des Animationsskripts, Bank im Byte +$02
    AnimLoop = 0x03,    // Schleifenmarke
    Body = 0x06,        // Metasprite oben (24 Bit, Bank im Byte +$08)
    Attributes = 0x0C,  // Palette, Spiegelung, Maskenerweiterung
    AnimTicks = 0x0E,
    State = 0x10,
    Flags = 0x12,  // Bit 8/9 Schleife, Bit 14/15 Ebene ausblenden; Bewegung: Bit 0 angestoßen, Bit 1 ausgewichen
    Flags14 = 0x14,
    Speed = 0x16,  // Tempo der Animation ($4D), Bit 0 ohne Ausweichen
    Level = 0x18,  // Bits 4-5
    X = 0x1A,
    Y = 0x1C,
    Height = 0x1E,
    Height2 = 0x20,
    Facing = 0x22,  // Richtung * 2 (0 oben, 4 rechts, 8 unten, 12 links)
    Target = 0x24,  // Ziel der Figur; beim Anlegen aus $2533 ($8FB100)
    HomeX = 0x26,   // Heimatlage: $23DF/$23E1 oder die Lage beim Anlegen
    HomeY = 0x28,
    Hp = 0x2A,
    Field2C = 0x2C,
    Charge = 0x2E,  // Ladestand bis $0400 (die Animations-VM setzt ihn mit $4E und $52 auf 0)
    Timer = 0x36,
    Timer2 = 0x38,
    Cell = 0x3A,      // Byteversatz der Zelle im Raster
    CellAttr = 0x3C,  // Kollisionswort der Zelle; Bits 8-11 und 12 sind die Sichtbarkeit der Anzeige
    Refs = 0x3E,      // Zahl der Skripte, die die Figur halten
    Leash = 0x40,     // Gegner: so weit darf sie von der Heimat weg ($8FDA51), 0 = ohne
    Field42 = 0x42,
    Field44 = 0x44,
    Next = 0x5E,  // nächste Figur der Kette
    Stats = 0x60,
    CellPos = 0x62,
    MaxStep = 0x64,
    NpcScript = 0x66,  // SET_NPC_SCRIPT: zweites Wort (Skriptnummer)
    Talk = 0x68,       // Bit 6: ansprechbar; Bit 9 für $53
    Attached1 = 0x6A,
    Attached2 = 0x6C,
    HudSprite = 0x6E,  // Metasprite der HUD-Figur, Bank im Wort +$70
    HudSpriteBank = 0x70,
    Palette = 0x74,  // Palettenwort der Figur ($90CD19)
    Field76 = 0x76,
    Behaviour = 0x78,       // Zustand der Gegnerlogik und des Begleiters
    BehaviourUntil = 0x7A,  // sein Ende im Bildtakt $0B19
    Partner = 0x80,
    DrawKind = 0x82,  // 0: its own picture, 2: only its place, 4: its segments
    Segments = 0x86,  // slot of its segments (sprite/segments.h), 0 = none
    ScriptCall = 0x88,
    ScriptArg = 0x8A,
    Spawner = 0x8C,  // entry of the spawner list that made the figure, 0 = none; such a figure joins the chain at once
                     // ($8FC41E)
    HudSlot = 0x8E,
    Attached3 = 0x98,
    LastDamage = 0xAA,  // Junge und Hund: letzter Schaden ($8FC1F5)
    Revive = 0xAC,      // Junge und Hund: nicht 0 = die Figur steht beim nächsten Tod wieder auf ($9084EB)
};

}  // namespace evermore

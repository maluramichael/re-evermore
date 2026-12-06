#pragma once
// Animations-VM der Figuren (Verteiler $9080D2, Sprungtabelle $908000, Europa-ROM; secret-of-evermore-re
// docs/sprites.md): ein Takt je Figur und Bild setzt aus dem Animationsskript die Metasprite-Zeiger, Wartezähler,
// Schleifenmarke, Tempo und Zeichenart. Geprüft Aufruf für Aufruf gegen die Spur tools/mesen/sprite_anim.lua.
//
// Die VM arbeitet auf dem Figurenblock, wie er im WRAM steht, weil einzelne Opcodes ($32, $39) beliebige Felder
// setzen. Nach außen gibt ActorBlock nur benannte Zugriffe (Lage, Richtung, Bild, Skriptstart); die Versätze kennt
// nur engine/sprite. Was Opcodes außerhalb der Animation auslösen (Bewegung $41/$42 über $8FAD02, Ton $2E,
// $4B, Skriptaufrufe in $53), baut die VM nicht nach: der Takt meldet es in AnimTick::outside.
#include <array>
#include <cstdint>
#include <string>

#include "sprite/actor.h"
#include "sprite/sprite_rom.h"

namespace evermore {

// Wörter des Figurenblocks, die Steuerung und Bewegung (scene/player) lesen und schreiben; Versätze wie im WRAM
// (secret-of-evermore-re docs/sprites.md und docs/movement.md).
enum class ActorWord : std::uint8_t {
    AnimLoop = 0x03,  // Schleifenmarke des Animationsskripts (Bank in +$02)
    Attributes = 0x0C,
    State = 0x10,
    Flags = 0x12,
    Flags14 = 0x14,
    Speed = 0x16,
    Level = 0x18,
    X = 0x1A,
    Y = 0x1C,
    Height = 0x1E,
    Height2 = 0x20,
    Facing = 0x22,
    Hp = 0x2A,
    Charge = 0x2E,
    Timer = 0x36,
    Timer2 = 0x38,
    Cell = 0x3A,
    CellAttr = 0x3C,
    Next = 0x5E,
    Stats = 0x60,
    CellPos = 0x62,
    MaxStep = 0x64,
    Talk = 0x68,  // Bit 6: ansprechbar
    Attached1 = 0x6A,
    Attached2 = 0x6C,
    HudSprite = 0x6E,  // Metasprite der HUD-Figur, Bank im Wort +$70
    HudSpriteBank = 0x70,
    Partner = 0x80,
    HudSlot = 0x8E,
    Attached3 = 0x98,
};

class ActorBlock {
public:
    static constexpr std::size_t kSize = 0xAE;
    std::array<std::uint8_t, kSize> bytes{};  // wie im WRAM, für Einstieg und Prüfung

    std::uint16_t get(ActorWord w) const;
    void set(ActorWord w, std::uint16_t v);
    std::uint16_t x() const;
    std::uint16_t y() const;
    void set_position(std::uint16_t x, std::uint16_t y);
    std::uint8_t facing() const;              // Richtung * 4 (0 oben, 4 rechts, 8 unten, 12 links)
    std::uint32_t body() const;               // Metasprite oben, 24 Bit
    std::uint32_t feet() const;               // Metasprite unten
    std::uint32_t script() const;             // Animationsskript: Bank und Zeiger
    void start_script(std::uint32_t script);  // wie $90817B: Zeiger und Marke setzen, Warten 1
    // Figur mit Bedeutung für die Anzeige (prio_flag wie actor_from_bytes).
    Actor actor(std::uint16_t prio_flag) const;
};

struct AnimTick {
    bool complete = true;         // false: der Takt wurde nicht übernommen (Opcode nicht nachgebaut oder kein Ende)
    std::uint8_t stopped_at = 0;  // der Opcode dazu ($FF: 256 Opcodes ohne Ende)
    std::string outside;          // ausgelöste, nicht nachgebaute Wirkungen, z. B. "41 2E "
};

// Bewegung der Opcodes $41 und $42 ($D086AE, $D08671 über $8FAD02): braucht Karte und Figuren, deshalb führt sie die
// Szene aus (scene/player). Der Handler arbeitet auf dem Block des laufenden Takts.
class AnimMotion {
public:
    virtual ~AnimMotion() = default;
    virtual void step(ActorBlock& block, std::int8_t operand) = 0;  // $42
    virtual void stop(ActorBlock& block) = 0;                       // $41
};

// Ein Takt für die Figur am WRAM-Platz entity (die VM unterscheidet Figuren nach ihrer Adresse, $D083ED,
// $D08926). Nur bei complete ändert sich block. Ohne motion meldet der Takt $41 und $42 in outside.
AnimTick anim_tick(const SpriteRom& rom, ActorBlock& block, std::uint16_t entity, AnimMotion* motion = nullptr);

}  // namespace evermore

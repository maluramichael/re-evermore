#pragma once
// Effektliste des Spiels im WRAM-Abbild der Szene: acht Plätze zu $2C Byte ab $7E6387, vergeben im Ring ($0EC4).
// Darin stehen die Geschosse (Animationsbefehl $4C, $90DCC7: Thunder Ball der Bazooka, Schuss der Guardbots) und die
// Blitze (Skriptbefehl $B5, $90DCE3 mit Satz $90:DB19). Der Takt $90DE81 läuft am Ende des Figurendurchlaufs
// $8FAF5F; Geschosse kommen über $90DBC1 in die Anzeigeliste, Blitze zeichnet ihr Takt selbst ($91CA79).
//
// Platz (Versätze wie im Original): +$00..$0B Animationsblock, +$0C Attribute, +$10 Besitzer (0 = frei), +$14/+$16
// Lage (Geschoss: Pixel * 16, Blitz: Pixel), +$18 Abschusshöhe, +$1A Blick, +$1E Restbilder, +$20/+$22
// Geschwindigkeit (Blitz: Ziel), +$24 Lebensdauer des Blitzes, +$26 Taktart, +$28 Stärke, +$2A Angriffsart.
#include <cstdint>
#include <string>
#include <vector>
#include "core/span.h"

#include "combat/data.h"
#include "core/bytes.h"
#include "scene/fight.h"
#include "sprite/actor.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"
#include "sprite/sprite_snes.h"

namespace evermore {

namespace effect_list {
inline constexpr std::uint16_t kFirst = 0x6387, kSize = 0x2C, kEnd = 0x64E7, kRing = 0x0EC4;
inline constexpr int kSlots = 8;
}  // namespace effect_list

// $90DC44: alle Plätze frei, Ring auf den ersten.
void clear_effect_list(evermore::span<std::uint8_t> wram);

// Befehl $4C ($90DCC7) der Figur owner, deren Arbeitsblock block ist. Satzarten ohne Nachbau stehen danach in
// unsupported.
void launch_projectile(evermore::span<std::uint8_t> wram, const SpriteRom& rom, const combat::CombatRom& tables,
                       const Fight& fight, std::uint16_t owner, const ActorBlock& block, const AnimLaunch& shot,
                       std::string& unsupported);

// Blitz vom Skriptbefehl $B5: Start, Ziel und Lebensdauer in Kartenpixeln bzw. Durchläufen.
struct BoltLaunch {
    std::uint16_t owner = 0;
    std::uint16_t x = 0, y = 0, height = 0;
    std::uint16_t target_x = 0, target_y = 0;
    std::uint16_t life = 0;
    std::uint16_t attributes = 0;  // +$0C: OBJ-Palette * 2
    std::uint16_t power = 0;       // Satz +$16 ($90DC8E), 0 = die Stärke des Besitzers ($8FBFC0)
    std::uint16_t kind = 0;        // Satz +$14: Angriffsart
};
// Den Platz füllt wie bei Geschossen $90DC58 (Blick des Besitzers, Stärke, Angriffsart); fight rechnet die Stärke.
void add_bolt(evermore::span<std::uint8_t> wram, const BoltLaunch& bolt, const Fight& fight);

// $90DE81: jeder belegte Platz einen Takt. Geschosse fliegen und treffen (fight), Blitze hängen ihre Glieder an
// draws. error bleibt leer, wenn alles nachgebaut ist; unsupported nennt Treffer ohne Nachbau.
struct EffectTick {
    std::vector<SpriteDraw>& draws;
    std::string error, unsupported;
};
void tick_effects(evermore::span<std::uint8_t> wram, const SpriteRom& rom, Fight& fight, EffectTick& out);

// $90DBC1: die Geschosse mit Bild, in Platzfolge, für die Anzeigeliste.
std::vector<ShotSprite> projectile_sprites(Bytes wram);

// $80AEAB: Richtung von (0, 0) nach (dx, dy) in 256 Stufen (0 rechts, $40 unten), über die Divisionseinheit und die
// Tabelle $80:8B25; adx und ady sind die Beträge ($12, $14).
std::uint16_t aim_direction(const SpriteRom& rom, std::int16_t dx, std::int16_t dy, std::uint16_t& adx,
                            std::uint16_t& ady);

// $80B01C: Geschwindigkeit in Richtung direction mit dem Betrag speed (Sinustabelle $80:88A3).
struct Velocity {
    std::uint16_t x = 0, y = 0;
};
Velocity aimed_velocity(const SpriteRom& rom, std::uint16_t direction, std::uint16_t speed);

}  // namespace evermore

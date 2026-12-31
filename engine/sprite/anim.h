#pragma once
// Animations-VM der Figuren (Verteiler $9080D2, Sprungtabelle $908000, Europa-ROM; secret-of-evermore-re
// docs/sprites.md): ein Takt je Figur und Bild setzt aus dem Animationsskript die Metasprite-Zeiger, Wartezähler,
// Schleifenmarke, Tempo und Zeichenart. Geprüft Aufruf für Aufruf gegen die Spur tools/mesen/sprite_anim.lua.
//
// Die VM arbeitet auf dem Figurenblock, wie er im WRAM steht, weil einzelne Opcodes ($32, $39) beliebige Felder
// setzen. Nach außen gibt ActorBlock nur benannte Zugriffe (Lage, Richtung, Bild, Skriptstart); die Versätze kennt
// nur engine/sprite. Was Opcodes außerhalb der Animation auslösen (Bewegung, Hieb, Geschoss, Ton), geht an den
// AnimHost der Szene; was niemand übernimmt ($4B, Skriptaufrufe in $53), meldet der Takt in AnimTick::outside.
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include "core/span.h"

#include "sprite/actor.h"
#include "sprite/actor_word.h"
#include "sprite/sprite_rom.h"

namespace evermore {

class ActorBlock {
public:
    static constexpr std::size_t kSize = 0xAE;
    std::array<std::uint8_t, kSize> bytes{};  // wie im WRAM, für Einstieg und Prüfung

    std::uint16_t get(ActorWord w) const;
    void set(ActorWord w, std::uint16_t v);
    // Wort an einem beliebigen Versatz (Opcodes $32, $39); jenseits des Blocks 0 bzw. ohne Wirkung.
    std::uint16_t word(std::size_t at) const;
    void set_word(std::size_t at, std::uint16_t v);
    std::uint16_t x() const;
    std::uint16_t y() const;
    void set_position(std::uint16_t x, std::uint16_t y);
    std::uint8_t facing() const;              // Richtung * 4 (0 oben, 4 rechts, 8 unten, 12 links)
    std::uint32_t body() const;               // Metasprite oben, 24 Bit
    std::uint32_t feet() const;               // Metasprite unten
    std::uint32_t script() const;             // Animationsskript: Bank und Zeiger
    void start_script(std::uint32_t script);  // wie $90817B: Zeiger und Marke setzen, Warten 1
    // $908124: wie start_script, aber ein Skript, das schon läuft (Marke und Bank gleich), bleibt. true: neu.
    bool switch_script(std::uint32_t script);
    // Figur mit Bedeutung für die Anzeige (prio_flag wie actor_from_bytes).
    Actor actor(std::uint16_t prio_flag) const;
};

struct AnimTick {
    bool complete = true;         // false: der Takt wurde nicht übernommen (Opcode nicht nachgebaut oder kein Ende)
    std::uint8_t stopped_at = 0;  // der Opcode dazu ($FF: 256 Opcodes ohne Ende)
    std::string outside;          // ausgelöste, nicht nachgebaute Wirkungen, z. B. "41 2E "
    std::uint16_t palette_request = 0;  // $4B: Palette (Zeiger in Bank $90) für $90CD7F, 0 = keine
    std::uint16_t row_palette = 0;      // $49: Palette für die OBJ-Zeile 3 ($90CE9B), 0 = keine
    std::uint16_t row2_palette = 0;     // $4A: Palette für die OBJ-Zeile 2 ($90CEB5), 0 = keine
    // $53 am Schleifenende mit +$88: Slot der Skript-VM (+$88) bekommt die Bits +$8A in +9 ($8CD3D9); 0 = keiner.
    std::uint16_t wake_slot = 0, wake_bits = 0;
};

// Hiebkasten des Befehls $47: Mitte relativ zur Figur, Breite und Höhe.
struct AnimStrike {
    std::int8_t dx = 0, dy = 0;
    std::uint8_t width = 0, height = 0;
};

// Abschuss des Befehls $4C: Geschoss-Satz in Bank $90, Versatz zur Figur und Höhe (in 16 Pixeln).
struct AnimLaunch {
    std::uint16_t record = 0;
    std::int8_t dx = 0, dy = 0, dz = 0;
};

// The blend of the background palettes ($90D42B): toward 16 colors in bank $90, from one amount to another in steps.
struct ColorBlend {
    std::uint16_t colors = 0, amount = 0, end = 0, step = 0;
};

// Was Opcodes außerhalb der Animation auslösen und Karte oder Figuren braucht: die Szene führt es aus (scene/player),
// auf dem Block des laufenden Takts. Wer step, stop oder random überschreibt, bekommt die Bewegung und den Zufall;
// die übrigen Rufe sind freiwillig (false: der Takt meldet den Befehl in outside).
class AnimHost {
public:
    virtual ~AnimHost() = default;
    virtual void step(ActorBlock& block, std::int8_t operand) = 0;  // $42 ($D08671 über $8FAD02)
    virtual void stop(ActorBlock& block) = 0;                       // $41 ($D086AE)
    // Zufall $80859B auf dem Speicher der Szene (Wartezeit $1F); carry: Übertrag hinein.
    virtual std::uint16_t random(bool carry) = 0;
    virtual bool strike(ActorBlock& /*attacker*/, const AnimStrike& /*box*/) { return false; }  // $47 ($8FB597)
    virtual bool launch(ActorBlock& /*owner*/, const AnimLaunch& /*shot*/) { return false; }    // $4C ($90DCC7)
    virtual bool sound(std::uint16_t /*command*/) { return false; }                             // $2E ($8C8662)
    virtual std::optional<std::uint16_t> flight_height() { return std::nullopt; }               // $0E98, for $44
    // $5F ($908989): the block is an effect that flies; it goes on and is drawn at its place with the new picture.
    virtual bool fly(ActorBlock& /*block*/) { return false; }
    virtual bool blend(const ColorBlend& /*to*/) { return false; }  // $3E ($908AAC)
    // The slot of a figure's segments ($57 to $59), empty without one.
    virtual evermore::span<std::uint8_t> segment_slot(std::uint16_t /*address*/) { return {}; }
    virtual bool idle_timer() { return false; }  // $51 ($8FB23E): Zeitgeber $1466 aus dem Zufall
    // $3F, $40 ($9088C1, $9088F8): Kommando $30 mit value, die Parameter des nächsten Klangs.
    virtual bool sound_params(std::uint16_t /*value*/) { return false; }
    // $48 ($908815): die Figur steht auf Grund, der die Aktion beendet ($8FB885); true: sie hat jetzt ihr Standbild,
    // der Takt läuft an ihrem gespeicherten Zeiger weiter. Ohne Szene leer.
    virtual std::optional<bool> end_on_ground(ActorBlock& /*block*/) { return std::nullopt; }
    // $4F bei HP 0 ($9084C4): true, wenn die Figur jetzt ein anderes Skript hat; der Takt läuft dann darin weiter.
    virtual bool die(ActorBlock& /*block*/) { return false; }
    // $53 bei HP 0 ($9083D8): script: das Todesskript +$66 steht noch aus; monster: die Figur geht aus der Kette
    // ($8FB28F). Ohne Szene meldet der Takt den Befehl in outside.
    virtual bool gone(ActorBlock& /*block*/, bool /*script*/, bool /*monster*/) { return false; }
    // Wort der Partnerfigur +$80 für $54; ohne Szene leer.
    virtual std::optional<std::uint16_t> partner_word(std::uint16_t /*partner*/, ActorWord /*field*/) {
        return std::nullopt;
    }
};

// Ein Takt für die Figur am WRAM-Platz entity (die VM unterscheidet Figuren nach ihrer Adresse, $D083ED,
// $D08926). Nur bei complete ändert sich block. Ohne host meldet der Takt $41, $42 und die übrigen Wirkungen in
// outside.
AnimTick anim_tick(const SpriteRom& rom, ActorBlock& block, std::uint16_t entity, AnimHost* host = nullptr);

}  // namespace evermore

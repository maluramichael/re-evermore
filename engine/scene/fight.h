#pragma once
// Attacks and hits on figure blocks in the scene's WRAM image. This code reads the state, applies the rules
// from engine/combat, and writes the result where the game stores it (figure blocks, ammunition $2345, $0EA2).
// Derivation: secret-of-evermore-re docs/combat.md.
//
// Uses the scene's random state ($80859B on $0133-$013A). The original also advances it in the idle loop as
// often as CPU time allows. The engine omits that loop, and tests alone restore the recorded state
// (PassSeam, docs/architecture.md).
//
// The caller supplies the working block for the figure whose turn is active. Fight reads and writes all
// other figures in the image. An instance lives for one call or pass (like ControlBlocks).
#include <cstdint>
#include <optional>
#include <string>
#include "core/span.h"

#include "combat/data.h"
#include "combat/rules.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"

namespace evermore {

// An attack looking for targets: its attacker, hitbox, attack type (index in $8FB65F, $0E9C) and, for
// projectiles, strength ($0E9E).
struct Blow {
    std::uint16_t attacker = 0;  // Figure block in the image
    combat::StrikeArea area;
    std::uint16_t kind = 0;
    std::uint16_t power = 0;
};

enum class DamageCheat : std::uint8_t { Off, On };

// What a hit triggers on the target: a reaction started by the caller, a figure script (+$68 bit 8) and new
// HP numbers in the HUD ($8F911A).
struct Suffered {
    std::uint16_t action = 0;  // Action table entry, 0 = none
    std::optional<std::uint16_t> script;
    bool hud = false;
    bool spared = false;  // immortal prevented death
};

// Damage a script gives a figure: defended takes the defence off and rolls like a blow, reacts starts the hit reaction.
struct ScriptDamage {
    std::uint16_t amount = 0;
    bool defended = false, reacts = true, number = true;  // number: it floats over the head
};

// What death triggers: the death animation and death script (+$68 bit 9, number from +$66).
struct Death {
    std::uint16_t action = 0;  // 0 = none
    std::optional<std::uint16_t> script;
    bool down = false;                          // The boy or dog has fallen. The scene reloads their palette ($90CDFF).
    bool boy_level = false, dog_level = false;  // a level gained, with new HP numbers in the HUD ($8F911A)
};

// $143E: A value other than 0 or $FFFF means the boy has fallen. The next pass starts Game Over ($8EE41F).
inline constexpr std::size_t kGameOverRequest = 0x143E;

class Fight final : private combat::RandomSource {
public:
    // wram: 128 KiB, $7E0000 at 0. tables: nullptr without combat banks (test data), so no attacks hit.
    Fight(evermore::span<std::uint8_t> wram, const SpriteRom& rom, const combat::CombatRom* tables,
          DamageCheat cheat = DamageCheat::Off)
        : wram_(wram), rom_(rom), tables_(tables), damage_cheat_(cheat) {}

    // $9082D8: The figure in block attacks. Deducts ammunition, sets facing and +$10, and returns the action
    // table entry the caller starts ($908124). 0 = no attack.
    std::uint16_t attack(ActorBlock& block);
    // $8FB597 (command $47): The strike of the figure at address, using its current block position.
    Blow aim(std::uint16_t address, const ActorBlock& block, const AnimStrike& box) const;
    // The strike against targets. block is the attacker's working block.
    void strike(const Blow& blow, ActorBlock& block);
    // $8FB5A3: Apply blow to all figures in the chain. attacker is the attacker's block (the owner for
    // projectiles). Returns true when the attack is spent (a projectile hit).
    bool resolve(const Blow& blow, ActorBlock& attacker);
    // $8FC185 for a figure with pending damage: HP, number above the head, flags and reaction.
    // immortal (god mode): The boy and dog keep at least 1 HP.
    Suffered suffer(std::uint16_t address, ActorBlock& block, bool immortal = false);
    // $8FC0B6, without reaction $8FC103, without number and reaction $8FC0C7: damage from a script, suffer() takes it
    // in the next pass. Unlike a blow it asks for no immunity, has no upper limit, names no attacker and does not wait
    // a pass (kHitDelay).
    void hurt(std::uint16_t target, const ScriptDamage& damage);
    // $919CA6, $8FC068: a spell of this strength; the figure's resistance takes a part off, a blocking figure all of
    // it. Returns the damage as the script counts it.
    std::uint16_t enchant(std::uint16_t target, std::uint16_t strength, std::uint16_t caster = 0);
    // $8FC150 after a miss: Dodge animation entry, 0 = none. Without an animation, "miss" appears above the figure.
    std::uint16_t evade(std::uint16_t address, ActorBlock& block);
    // $9084C4 (command $4F at 0 HP): Death script, then for a monster, experience, money and a loot roll (loot
    // makes it interactable). The original leaves the boy and dog to their death script, which heals them on map
    // 70. Without a script, they fall. The dog stays down (scene/partner), and the boy's death ends the game
    // (kGameOverRequest).
    Death die(std::uint16_t address, ActorBlock& block);
    // $8FBFC0: Strength of this figure's strike or shot, based on its charge.
    std::uint16_t power(std::uint16_t address, const ActorBlock& block) const;

    // Unimplemented branch since the last read. Empty means none.
    const std::string& unsupported() const { return unsupported_; }

private:
    std::uint16_t draw(bool carry) override;
    std::uint16_t r16(std::size_t at) const;
    void w16(std::size_t at, std::uint16_t v);
    combat::FighterStats stats(std::uint16_t record) const;
    bool target_of(const Blow& blow, const ActorBlock& attacker, std::uint16_t target) const;
    bool apply(const Blow& blow, ActorBlock& attacker, std::uint16_t target);
    bool roll(const Blow& blow, ActorBlock& attacker, std::uint16_t target);
    void fall(std::uint16_t address, ActorBlock& block, Death& death);
    std::uint16_t reward(const combat::FighterStats& monster, Death& death);
    bool gain(combat::PartyMember who, std::uint32_t reward);
    bool forces_max_damage(std::uint16_t attacker, std::uint16_t target, const combat::DamageEntry& entry) const;
    void enter(std::uint16_t target, const combat::DamageEntry& entry);
    void wound(const Blow& blow, const ActorBlock& attacker, std::uint16_t target, std::uint16_t power, bool sting);
    void practise(bool boy);  // Weapon practice after a killing blow
    void notice(std::uint16_t attacker, std::uint16_t attacker_record, std::uint16_t target);

    evermore::span<std::uint8_t> wram_;
    const SpriteRom& rom_;
    const combat::CombatRom* tables_;
    DamageCheat damage_cheat_;
    std::string unsupported_;
};

}  // namespace evermore

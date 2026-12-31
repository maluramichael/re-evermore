#pragma once
// Ring menu (engine/menu) on the field: requests and opening condition ($8EE4D9, $8EA091), buttons from $0104,
// changes to game state (camera at $143C, gray enemies, remembered ring +$90, weapon, ammunition, equipment,
// title window $034D), and icon animation. scene/ring_snes draws sprites, colors and frames from this state.
// The main loop is paused while a ring is open, and each step is one video frame. Derivation:
// secret-of-evermore-re docs/ring-menu.md.
//
// A shop opens its buy and sell rings here too (open_shop): a trade changes money and inventory
// (docs/slice/laden.md).
//
// scene/field_page handles pages, scene/field_target handles targeting, and scene/effect_script handles item
// effects. Formulas are missing. From formula targeting, Y returns to the ring and B closes it.
#include <array>
#include <cstdint>
#include <optional>
#include "core/span.h"

#include "combat/data.h"
#include "menu/ring.h"
#include "sprite/anim.h"
#include "sprite/sprite_rom.h"
#include "text/font.h"
#include "text/window.h"

namespace evermore {

// Requests for a ring and its answers to a script (bits in field_ring.cpp); bit 0: the boy cannot open one.
inline constexpr std::size_t kRingRequest = 0x05A9;

inline constexpr std::size_t kRequestFigure = 0x05A7;

class FieldRing {
public:
    // tables (game::GameData, read at the extraction boundary) and rom must outlive the ring.
    FieldRing(const menu::RingRom& tables, Bytes rom) : tables_(&tables), ring_(tables), rom_(rom) {
        if (combat::CombatRom::covers(rom)) combat_.emplace(rom);
    }

    bool active() const { return ring_.active(); }
    // Y or X in the player routine requests a ring at the start of the next iteration ($05A7, $05A9).
    static void request(evermore::span<std::uint8_t> wram, std::uint16_t figure);
    static bool requested(Bytes wram);
    // $8EE4D9: Pick up one request, with the boy's first. The other stays pending until the next iteration. Empty if
    // there is no request or the screen is still dark ($8EA091).
    static std::optional<menu::RingOwner> take_request(evermore::span<std::uint8_t> wram);

    // One video frame: Open the ring or advance one step with held buttons (bits match Pad).
    menu::RingStep open(menu::RingOwner owner, evermore::span<std::uint8_t> wram, std::uint16_t held);
    menu::RingStep step(evermore::span<std::uint8_t> wram, std::uint16_t held);
    // $8CF3A3, $8CF3E7: the buy or sell ring of the shop list, around the figure keeper. Not active() afterwards: the
    // list has no ring, or there is nothing to sell.
    menu::RingStep open_shop(evermore::span<std::uint8_t> wram, std::uint16_t keeper, bool sell);
    bool selling() const { return selling_; }  // the last shop ring was a sell ring
    // What the script gets when the ring is shut. Buying: 0 closed with Y, 1 no room for more, 2 not enough money.
    // Selling: 0 closed with Y, 1 the last piece sold, 2 nothing to sell, 3 the piece is worn.
    static std::uint16_t shop_result(Bytes wram, bool sell);
    // After an interruption (targeting), return to the ring or close it immediately ($8EAD67).
    menu::RingStep resume(evermore::span<std::uint8_t> wram) { return after(ring_.resume(), wram); }
    menu::RingStep refuse(evermore::span<std::uint8_t> wram) { return after(ring_.refuse(), wram); }
    menu::RingStep close_now(evermore::span<std::uint8_t> wram) { return after(ring_.close_now(), wram); }
    // $8EA39E, after the ring closes: Restore gray enemies, write the ring type to +$90 and clear $143C.
    void leave(evermore::span<std::uint8_t> wram) const;

    const menu::Ring& menu() const { return ring_; }
    const menu::RingRom& tables() const { return *tables_; }
    // Animation blocks for the open ring's icons ($06A3 + 16 i). Their bodies are the icon images.
    const ActorBlock& icon(int index) const { return icons_[static_cast<std::size_t>(index)]; }

    // $8EA15D-$8EA1B0: Title window in the structure at $034D, pattern from $0B15.
    static void setup_title_window(evermore::span<std::uint8_t> wram);
    // Write the selected entry's title into the cleared window.
    void write_title(TextWindow& window, const Font& font, Bytes wram) const;

private:
    menu::RingStep after(menu::RingStep step, evermore::span<std::uint8_t> wram);
    menu::RingStep sell(menu::RingStep step, evermore::span<std::uint8_t> wram);
    menu::RingTitle title(Bytes wram) const;
    void load_icons();
    void animate_icons();
    void apply_outcome(const menu::RingStep& step, evermore::span<std::uint8_t> wram) const;

    const menu::RingRom* tables_;
    menu::Ring ring_;
    SpriteRom rom_;
    std::optional<combat::CombatRom> combat_;  // Values after equipping armor
    std::array<ActorBlock, menu::RingList::kMax> icons_{};
    bool selling_ = false;
};

}  // namespace evermore

#include "scene/field_ring.h"

#include <string>
#include <vector>

#include "core/bytes.h"
#include "scene/actors.h"
#include "scene/pad.h"
#include "scene/party.h"
#include "script/memory.h"
#include "script/text_box.h"

namespace evermore {
namespace {

using menu::RingKeys;
using menu::RingOutcome;
using menu::RingOwner;

constexpr std::uint16_t kRequestBoy = 0x0002, kRequestDog = 0x0004, kRequestBlocked = 0x0001, kRingRan = 0x8000;
constexpr std::uint8_t kMinBrightness = 8;
constexpr std::size_t kRingFigureWord = 0x143C;
constexpr std::size_t kRememberedRing = 0x90;  // Figure block: stack slot times 2
constexpr std::uint16_t kFigureUnavailable = 0x1021, kMonsterState = 0x0300;
constexpr std::uint16_t kGrayRow = 0x0008, kOwnRowBits = 0x000E;  // Attribute word: OBJ row
constexpr std::size_t kWeaponRequest = 0x2441, kLoadedAmmo = 0x2349, kAmmoReset = 0x1436;
constexpr std::uint16_t kIconBlocks = 0x06A3, kIconBlockSize = 16;
// Results of a shop ring in $05A9 ($8E8E39, $8E8FD0): the ring closes at once, or opens not at all.
constexpr std::uint16_t kTooPoor = 0x10, kNoRoom = 0x20;
constexpr std::uint16_t kSoldOut = 0x10, kNothingToSell = 0x20, kWorn = 0x40;
constexpr std::uint8_t kSoundTraded = 0x43;

std::uint16_t word(Bytes wram, std::size_t at) {
    return peek_u16(wram, at);
}

void write_word(evermore::span<std::uint8_t> wram, std::size_t at, std::uint16_t v) {
    if (at + 1 < wram.size()) write_u16(wram, at, v);
}

RingKeys ring_keys(std::uint16_t latched) {
    constexpr std::uint16_t kNamed = Pad::Left | Pad::Right | Pad::Down | Pad::Up | Pad::B | Pad::Y | Pad::X;
    return {pressed(latched, Pad::Left), pressed(latched, Pad::Right), pressed(latched, Pad::Down),
            pressed(latched, Pad::Up),   pressed(latched, Pad::B),     pressed(latched, Pad::Y),
            pressed(latched, Pad::X),    (latched & ~kNamed) != 0};
}

std::uint16_t pad_mask(const RingKeys& k) {
    const std::array<std::pair<bool, Pad>, 7> pairs = {{{k.left, Pad::Left},
                                                        {k.right, Pad::Right},
                                                        {k.down, Pad::Down},
                                                        {k.up, Pad::Up},
                                                        {k.confirm, Pad::B},
                                                        {k.back, Pad::Y},
                                                        {k.partner, Pad::X}}};
    std::uint16_t m = 0;
    for (const auto& [on, key] : pairs)
        if (on) m = m | key;
    if (k.rest) m = static_cast<std::uint16_t>(m | Pad::A | Pad::L | Pad::R | Pad::Start | Pad::Select);
    return m;
}

menu::RingActors ring_actors(Bytes wram) {
    const auto figure = [wram](std::uint16_t block) {
        return menu::RingFigure{
            {word(wram, block + actors::w(ActorWord::X)), word(wram, block + actors::w(ActorWord::Y))},
            (word(wram, block + actors::w(ActorWord::State)) & kFigureUnavailable) == 0};
    };
    return {figure(actors::kBoy), figure(actors::kDog)};
}

// All secondary figure slots, including empty ones, as in $90CCD8 and $90CC8C.
template <class F>
void for_each_npc_block(F&& f) {
    for (std::uint16_t i = 0; i < actors::kNpcCount; ++i)
        f(static_cast<std::uint16_t>(actors::kNpcFirst + i * actors::kNpcSize));
}

void gray_monsters(evermore::span<std::uint8_t> wram) {
    for_each_npc_block([wram](std::uint16_t e) {
        if (word(wram, e + actors::w(ActorWord::State)) & kMonsterState)
            write_word(wram, e + actors::w(ActorWord::Attributes), kGrayRow);
    });
}

// What one purchase adds to which count, and the most the player can own ($8E8E39, $8E8F06, $8E8D6C).
struct Purchase {
    std::size_t count_at = 0;
    int amount = 1, most = 6;
};

Purchase purchase(menu::RingKind ring, std::uint16_t parameter) {
    if (ring == menu::RingKind::BuyIngredients) return {menu::kIngredients + parameter, 5, 99};
    if (ring == menu::RingKind::BuyGear) return {menu::kGearCounts + parameter / 2u - 1u};
    return {menu::kItemCounts + parameter};
}

// Takes the price and hands over the goods, or gives the reason why not. Money comes first, then the room.
std::uint16_t buy(evermore::span<std::uint8_t> wram, const Purchase& goods, std::uint16_t price) {
    const std::size_t purse = std::size_t{script::kMoney} + wram[script::kCurrency];
    const std::uint32_t money = peek_u24(wram, purse);
    if (money < price) return kTooPoor;
    const int count = wram[goods.count_at] + goods.amount;
    if (count > goods.most) return kNoRoom;
    wram[goods.count_at] = static_cast<std::uint8_t>(count);
    write_u24(wram, purse, money - price);
    return 0;
}

}  // namespace

void FieldRing::request(evermore::span<std::uint8_t> wram, std::uint16_t figure) {
    write_word(wram, kRequestFigure, figure);
    const std::uint16_t bit = figure == actors::kDog ? kRequestDog : kRequestBoy;
    write_word(wram, kRingRequest, static_cast<std::uint16_t>(word(wram, kRingRequest) | bit));
}

bool FieldRing::requested(Bytes wram) {
    return (word(wram, kRingRequest) & (kRequestBoy | kRequestDog)) != 0;
}

std::optional<RingOwner> FieldRing::take_request(evermore::span<std::uint8_t> wram) {
    const std::uint16_t request = word(wram, kRingRequest);
    const std::uint16_t bit = (request & kRequestBoy) ? kRequestBoy : request & kRequestDog;
    if (bit == 0) return std::nullopt;
    const RingOwner owner = bit == kRequestBoy ? RingOwner::Boy : RingOwner::Dog;
    write_word(wram, kRingRequest, static_cast<std::uint16_t>(request & ~bit));
    write_word(wram, kRequestFigure, owner == RingOwner::Boy ? actors::kBoy : actors::kDog);
    const std::uint8_t brightness = script::kBrightness < wram.size() ? wram[script::kBrightness] : 0;
    // A button press during a fade is lost because the player routine already consumed it.
    if ((brightness & script::kForcedBlank) || brightness < kMinBrightness || (request & kRequestBlocked))
        return std::nullopt;
    return owner;
}

menu::RingStep FieldRing::open(RingOwner owner, evermore::span<std::uint8_t> wram, std::uint16_t held) {
    store_pad_latch(wram, read_pad_latch(wram, held));
    gray_monsters(wram);
    write_word(wram, kRingRequest, static_cast<std::uint16_t>(word(wram, kRingRequest) | kRingRan));
    // The figure block (+$90) remembers the ring type even across handovers and dumps.
    ring_.remember(RingOwner::Boy, word(wram, actors::kBoy + kRememberedRing) / 2);
    ring_.remember(RingOwner::Dog, word(wram, actors::kDog + kRememberedRing) / 2);
    const menu::RingInventory inventory = menu::read_ring_inventory(*tables_, wram);
    return after(ring_.open(owner, ring_actors(wram), inventory), wram);
}

menu::RingStep FieldRing::step(evermore::span<std::uint8_t> wram, std::uint16_t held) {
    PadLatch latch = read_pad_latch(wram, held);
    const menu::RingInventory inventory = menu::read_ring_inventory(*tables_, wram);
    menu::RingStep out;
    if (ring_.suspended()) {
        // The formula is missing. Y returns to the ring and B closes it ($8EAD67).
        if (latch.take(static_cast<std::uint16_t>(Pad::Y)))
            out = ring_.resume();
        else if (latch.take(static_cast<std::uint16_t>(Pad::B)))
            out = ring_.close_now();
    } else {
        out = ring_.step(ring_keys(latch.latched()), inventory);
        latch.take(pad_mask(out.consumed));
    }
    store_pad_latch(wram, latch);
    return after(out, wram);
}

// $8E9FD7 clears the bits of the buy ring, $8E9EBE those of the sell ring.
menu::RingStep FieldRing::open_shop(evermore::span<std::uint8_t> wram, std::uint16_t keeper, bool sell) {
    selling_ = sell;
    write_word(wram, kRequestFigure, keeper);
    const std::uint16_t bits = sell ? kSoldOut | kNothingToSell | kWorn : kTooPoor | kNoRoom;
    write_word(wram, kRingRequest, static_cast<std::uint16_t>(word(wram, kRingRequest) & ~bits));
    const menu::RingPoint feet{word(wram, keeper + actors::w(ActorWord::X)),
                               word(wram, keeper + actors::w(ActorWord::Y))};
    const menu::ShopList shop = menu::read_shop_list(wram);
    if (!sell) return after(ring_.open_buy(shop, feet), wram);
    const menu::RingStep step = after(ring_.open_sell(shop, menu::read_ring_inventory(*tables_, wram), feet), wram);
    // $8E9EDB: a ring for the shop, but nothing in it. The original writes the whole word.
    if (!ring_.active() && menu::RingRom::sell_stack(shop.kinds)) write_word(wram, kRingRequest, kNothingToSell);
    return step;
}

std::uint16_t FieldRing::shop_result(Bytes wram, bool sell) {
    const std::uint16_t bits = word(wram, kRingRequest);
    if (sell) {
        if (bits & kSoldOut) return 1;
        if (bits & kNothingToSell) return 2;
        return (bits & kWorn) ? 3 : 0;
    }
    if (bits & kNoRoom) return 1;
    return (bits & kTooPoor) ? 2 : 0;
}

// $8E90CA, $8E8FD0: the second B sells one piece for the price of the title. A worn piece of gear needs a spare one.
menu::RingStep FieldRing::sell(menu::RingStep step, evermore::span<std::uint8_t> wram) {
    const menu::ShopList shop = menu::read_shop_list(wram);
    const menu::ShopEntry entry = menu::shop_entry(*tables_, shop, ring_.kind(), ring_.list());
    const bool gear = entry.ring == menu::RingKind::SellGear;
    const std::size_t count_at =
        gear ? menu::kGearCounts + step.parameter / 2u - 1u : menu::kItemCounts + step.parameter;
    if (gear && wram[count_at] < 2) {
        const std::uint16_t record = tables_->gear_record(step.parameter);
        for (const std::uint16_t at : menu::kGearAddress) {
            if (word(wram, at) != record) continue;
            write_word(wram, kRingRequest, static_cast<std::uint16_t>(word(wram, kRingRequest) | kWorn));
            return ring_.close_now();  // $8EAD67: without a picture
        }
    }
    // The original adds a word and the carry: 24 bits, no upper limit below that.
    const std::size_t purse = std::size_t{script::kMoney} + wram[script::kCurrency];
    write_u24(wram, purse, (peek_u24(wram, purse) + entry.price) & 0xFFFFFFu);
    --wram[count_at];
    step.sound = kSoundTraded;
    if (wram[count_at] != 0) return step;
    menu::RingStep reload = ring_.restock_sell(shop, menu::read_ring_inventory(*tables_, wram));
    if (!ring_.active()) write_word(wram, kRingRequest, kSoldOut);  // $8E9167: the whole word
    reload.sound = kSoundTraded;
    reload.outcome = RingOutcome::Sell;
    return reload;
}

menu::RingStep FieldRing::after(menu::RingStep step, evermore::span<std::uint8_t> wram) {
    if (step.outcome == RingOutcome::Buy) {
        const menu::ShopEntry entry =
            menu::shop_entry(*tables_, menu::read_shop_list(wram), ring_.kind(), ring_.list());
        const std::uint16_t refused = buy(wram, purchase(entry.ring, step.parameter), entry.price);
        write_word(wram, kRingRequest, static_cast<std::uint16_t>(word(wram, kRingRequest) | refused));
        if (refused != 0) return ring_.close_now();  // $8EAD67: without a picture
        step.sound = kSoundTraded;
    }
    if (step.outcome == RingOutcome::Sell) {
        step = sell(step, wram);
        if (!ring_.active()) return step;
    }
    if (step.icons_loaded) load_icons();
    if (step.drawn) animate_icons();
    apply_outcome(step, wram);
    // $143C: Figure whose ring is open. The camera follows it ($909EC3).
    if (ring_.active()) {
        const std::uint16_t owner = ring_.owner() == RingOwner::Dog ? actors::kDog : actors::kBoy;
        write_word(wram, kRingFigureWord, ring_.shop() ? word(wram, kRequestFigure) : owner);
    }
    return step;
}

// $8EAEBC: Load each entry's animation from its record and run the first tick ($9080CE).
void FieldRing::load_icons() {
    for (int i = 0; i < ring_.list().count; ++i) {
        const auto n = static_cast<std::size_t>(i);
        ActorBlock& b = icons_[n];
        b = {};
        b.start_script(action_script(rom_, tables_->entry(ring_.list().ids[n]).animation));
        anim_tick(rom_, b, static_cast<std::uint16_t>(kIconBlocks + kIconBlockSize * i));
    }
}

// Each draw ticks every icon ($8EB431), including the currently hidden one.
void FieldRing::animate_icons() {
    for (int i = 0; i < ring_.list().count; ++i)
        anim_tick(rom_, icons_[static_cast<std::size_t>(i)],
                  static_cast<std::uint16_t>(kIconBlocks + kIconBlockSize * i));
}

void FieldRing::apply_outcome(const menu::RingStep& step, evermore::span<std::uint8_t> wram) const {
    switch (step.outcome) {
        case RingOutcome::EquipWeapon:  // $8E91AC
            write_word(wram, kWeaponRequest, step.parameter);
            break;
        case RingOutcome::LoadAmmo:  // $8E91EF
            if (kLoadedAmmo < wram.size()) wram[kLoadedAmmo] = static_cast<std::uint8_t>(step.parameter);
            write_word(wram, kAmmoReset, 0xFFFF);
            write_word(wram, kWeaponRequest, menu::kBazooka);
            break;
        case RingOutcome::ToggleGear: {  // $8E922B
            menu::RingInventory inventory = menu::read_ring_inventory(*tables_, wram);
            menu::toggle_gear(inventory, *tables_, step.parameter);
            for (std::size_t i = 0; i < menu::kGearAddress.size(); ++i)
                write_word(wram, menu::kGearAddress[i], inventory.worn[i]);
            if (combat_) {
                refresh_party_values(wram, *combat_, combat::PartyMember::Boy);
                refresh_party_values(wram, *combat_, combat::PartyMember::Dog);
            }
            break;
        }
        default:
            break;
    }
}

void FieldRing::leave(evermore::span<std::uint8_t> wram) const {
    for_each_npc_block([wram](std::uint16_t e) {
        write_word(wram, e + actors::w(ActorWord::Attributes),
                   static_cast<std::uint16_t>(word(wram, e + actors::w(ActorWord::Palette)) & kOwnRowBits));
    });
    write_word(wram, kRingFigureWord, 0);
    if (ring_.shop()) return;  // $8EA3CE: only a figure remembers its ring
    const std::uint16_t figure = ring_.owner() == RingOwner::Dog ? actors::kDog : actors::kBoy;
    write_word(wram, figure + kRememberedRing, static_cast<std::uint16_t>(2 * ring_.remembered(ring_.owner())));
}

void FieldRing::setup_title_window(evermore::span<std::uint8_t> wram) {
    using namespace script;
    const auto set = [wram](std::uint16_t field, std::uint16_t v) { write_word(wram, kTextWindows + field, v); };
    set(kTextRow, 2);
    set(kTextCol, 2);
    set(kTextWidth, 28);
    set(kTextHeight, 2);
    set(kTextPixelHeight, 16);
    set(kTextSpace, 4);
    set(kTextSpacing, 1);
    set(kTextMargin, 4);
    set(kTextTop, 2);
    set(kTextGap, 0);
    set(kTextAttr, 0);
    set(kTextPattern, word(wram, script::kWindowPatternOption));
    // $8CB051: Line width and write position. Draw the frame and disable scrolling.
    set(kTextLineWidth, 28 * 8 - 2 * 4);
    set(kTextX, 4);
    set(kTextY, 2);
    set(kTextFlags, 0);
    set(kTextState, 2);
}

menu::RingTitle FieldRing::title(Bytes wram) const {
    const menu::RingInventory inventory = menu::read_ring_inventory(*tables_, wram);
    if (!ring_.shop()) return ring_.title(inventory);
    return menu::shop_title(*tables_, inventory,
                            menu::shop_entry(*tables_, menu::read_shop_list(wram), ring_.kind(), ring_.list()));
}

void FieldRing::write_title(TextWindow& window, const Font& font, Bytes wram) const {
    constexpr int kCoinMargin = 16;  // $8EAA38: the price leaves room for the coin
    const menu::RingTitle text = title(wram);
    std::string left(text.name);
    left += text.after_name;
    TextWriter(window, font, std::vector<std::uint8_t>(left.begin(), left.end())).run();
    if (text.right.empty()) return;
    const int margin = window.margin;
    if (ring_.shop()) window.x = window.margin = kCoinMargin;
    window.flags |= kTextRight;  // $8EA48A: Right-align the extra text.
    TextWriter(window, font, std::vector<std::uint8_t>(text.right.begin(), text.right.end())).run();
    window.flags &= ~kTextRight;
    window.margin = margin;
}

}  // namespace evermore

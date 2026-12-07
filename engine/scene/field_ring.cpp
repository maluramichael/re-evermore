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

constexpr std::size_t kPadLatch = 0x0104, kPadHeld = 0x0EC8;
constexpr std::size_t kRequestFigure = 0x05A7, kRequest = 0x05A9;
constexpr std::uint16_t kRequestBoy = 0x0002, kRequestDog = 0x0004, kRequestBlocked = 0x0001, kRingRan = 0x8000;
constexpr std::uint8_t kMinBrightness = 8;
constexpr std::size_t kRingFigureWord = 0x143C;
constexpr std::size_t kRememberedRing = 0x90;  // Figurenblock: Platz im Stapel mal 2
constexpr std::uint16_t kFigureUnavailable = 0x1021, kMonsterState = 0x0300;
constexpr std::uint16_t kGrayRow = 0x0008, kOwnRowBits = 0x000E;  // Attributwort: OBJ-Zeile
constexpr std::size_t kWeaponRequest = 0x2441, kLoadedAmmo = 0x2349, kAmmoReset = 0x1436;
constexpr std::uint16_t kIconBlocks = 0x06A3, kIconBlockSize = 16;
constexpr std::size_t kWindowPatternOption = 0x0B15;

std::uint16_t word(Bytes wram, std::size_t at) {
    return peek_u16(wram, at);
}

void write_word(std::span<std::uint8_t> wram, std::size_t at, std::uint16_t v) {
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

// $0104 aus dem Abbild nach dem NMI dieses Bildes ($80847A).
PadLatch latch_of(Bytes wram, std::uint16_t held) {
    PadLatch latch;
    latch.restore(word(wram, kPadHeld), word(wram, kPadLatch));
    latch.update(held);
    return latch;
}

void store(std::span<std::uint8_t> wram, const PadLatch& latch) {
    write_word(wram, kPadHeld, latch.held());
    write_word(wram, kPadLatch, latch.latched());
}

// Alle Nebenfiguren-Plätze, auch freie: so laufen $90CCD8 und $90CC8C.
template <class F>
void for_each_npc_block(F&& f) {
    for (std::uint16_t i = 0; i < actors::kNpcCount; ++i)
        f(static_cast<std::uint16_t>(actors::kNpcFirst + i * actors::kNpcSize));
}

void gray_monsters(std::span<std::uint8_t> wram) {
    for_each_npc_block([wram](std::uint16_t e) {
        if (word(wram, e + actors::w(ActorWord::State)) & kMonsterState)
            write_word(wram, e + actors::w(ActorWord::Attributes), kGrayRow);
    });
}

}  // namespace

void FieldRing::request(std::span<std::uint8_t> wram, std::uint16_t figure) {
    write_word(wram, kRequestFigure, figure);
    const std::uint16_t bit = figure == actors::kDog ? kRequestDog : kRequestBoy;
    write_word(wram, kRequest, static_cast<std::uint16_t>(word(wram, kRequest) | bit));
}

bool FieldRing::requested(Bytes wram) {
    return (word(wram, kRequest) & (kRequestBoy | kRequestDog)) != 0;
}

std::optional<RingOwner> FieldRing::take_request(std::span<std::uint8_t> wram) {
    const std::uint16_t request = word(wram, kRequest);
    const std::uint16_t bit = (request & kRequestBoy) ? kRequestBoy : request & kRequestDog;
    if (bit == 0) return std::nullopt;
    const RingOwner owner = bit == kRequestBoy ? RingOwner::Boy : RingOwner::Dog;
    write_word(wram, kRequest, static_cast<std::uint16_t>(request & ~bit));
    write_word(wram, kRequestFigure, owner == RingOwner::Boy ? actors::kBoy : actors::kDog);
    const std::uint8_t brightness = script::kBrightness < wram.size() ? wram[script::kBrightness] : 0;
    // Während einer Blende ist die Taste verloren: die Spielerroutine hat sie schon abgeholt.
    if ((brightness & script::kForcedBlank) || brightness < kMinBrightness || (request & kRequestBlocked))
        return std::nullopt;
    return owner;
}

menu::RingStep FieldRing::open(RingOwner owner, std::span<std::uint8_t> wram, std::uint16_t held) {
    store(wram, latch_of(wram, held));
    gray_monsters(wram);
    write_word(wram, kRequest, static_cast<std::uint16_t>(word(wram, kRequest) | kRingRan));
    // Die gemerkte Ringart steht im Figurenblock (+$90), auch nach Übergaben und Abzügen.
    ring_.remember(RingOwner::Boy, word(wram, actors::kBoy + kRememberedRing) / 2);
    ring_.remember(RingOwner::Dog, word(wram, actors::kDog + kRememberedRing) / 2);
    const menu::RingInventory inventory = menu::read_ring_inventory(*tables_, wram);
    return after(ring_.open(owner, ring_actors(wram), inventory), wram);
}

menu::RingStep FieldRing::step(std::span<std::uint8_t> wram, std::uint16_t held) {
    PadLatch latch = latch_of(wram, held);
    const menu::RingInventory inventory = menu::read_ring_inventory(*tables_, wram);
    menu::RingStep out;
    if (ring_.suspended()) {
        // Zielwahl, Gegenstand und Formel fehlen: Y führt zurück in den Ring, B schließt ihn ($8EAD67).
        if (latch.take(static_cast<std::uint16_t>(Pad::Y)))
            out = ring_.resume();
        else if (latch.take(static_cast<std::uint16_t>(Pad::B)))
            out = ring_.close_now();
    } else {
        out = ring_.step(ring_keys(latch.latched()), inventory);
        latch.take(pad_mask(out.consumed));
    }
    store(wram, latch);
    return after(out, wram);
}

menu::RingStep FieldRing::after(menu::RingStep step, std::span<std::uint8_t> wram) {
    if (step.icons_loaded) load_icons();
    if (step.drawn) animate_icons();
    apply_outcome(step, wram);
    // $143C: Figur des offenen Rings, die Kamera folgt ihr mit ($909EC3).
    if (ring_.active())
        write_word(wram, kRingFigureWord, ring_.owner() == RingOwner::Dog ? actors::kDog : actors::kBoy);
    return step;
}

// $8EAEBC: je Eintrag die Animation aus seinem Satz mit einem ersten Takt ($9080CE).
void FieldRing::load_icons() {
    for (int i = 0; i < ring_.list().count; ++i) {
        const auto n = static_cast<std::size_t>(i);
        ActorBlock& b = icons_[n];
        b = {};
        b.start_script(action_script(rom_, tables_->entry(ring_.list().ids[n]).animation));
        anim_tick(rom_, b, static_cast<std::uint16_t>(kIconBlocks + kIconBlockSize * i));
    }
}

// Jede Zeichnung ist ein Takt jedes Symbols ($8EB431), auch des gerade ausgeblendeten.
void FieldRing::animate_icons() {
    for (int i = 0; i < ring_.list().count; ++i)
        anim_tick(rom_, icons_[static_cast<std::size_t>(i)],
                  static_cast<std::uint16_t>(kIconBlocks + kIconBlockSize * i));
}

void FieldRing::apply_outcome(const menu::RingStep& step, std::span<std::uint8_t> wram) const {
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
            recompute_boy_stats(wram, rom_);
            recompute_dog_stats(wram, rom_);
            break;
        }
        default:
            break;
    }
}

void FieldRing::leave(std::span<std::uint8_t> wram) const {
    for_each_npc_block([wram](std::uint16_t e) {
        write_word(wram, e + actors::w(ActorWord::Attributes),
                   static_cast<std::uint16_t>(word(wram, e + actors::w(ActorWord::Palette)) & kOwnRowBits));
    });
    const std::uint16_t figure = ring_.owner() == RingOwner::Dog ? actors::kDog : actors::kBoy;
    write_word(wram, figure + kRememberedRing, static_cast<std::uint16_t>(2 * ring_.remembered(ring_.owner())));
    write_word(wram, kRingFigureWord, 0);
}

void FieldRing::setup_title_window(std::span<std::uint8_t> wram) {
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
    set(kTextPattern, word(wram, kWindowPatternOption));
    // $8CB051: Zeilenbreite und Schreibposition; mit Rahmen, ohne Aufrollen.
    set(kTextLineWidth, 28 * 8 - 2 * 4);
    set(kTextX, 4);
    set(kTextY, 2);
    set(kTextFlags, 0);
    set(kTextState, 2);
}

void FieldRing::write_title(TextWindow& window, const Font& font, Bytes wram) const {
    const menu::RingTitle title = ring_.title(menu::read_ring_inventory(*tables_, wram));
    std::string left(title.name);
    left += title.after_name;
    TextWriter(window, font, std::vector<std::uint8_t>(left.begin(), left.end())).run();
    if (title.right.empty()) return;
    window.flags |= kTextRight;  // $8EA48A: Zusatz rechtsbündig
    TextWriter(window, font, std::vector<std::uint8_t>(title.right.begin(), title.right.end())).run();
    window.flags &= ~kTextRight;
}

}  // namespace evermore

#include "scene/hud.h"

#include "core/bytes.h"
#include "script/memory.h"

namespace evermore {
namespace {

constexpr std::size_t kHudFlags = 0x0B29;
constexpr std::uint16_t kHudOn = 0x0001, kHudDrawn = 0x0002, kBoyBoxOff = 0x0004, kDogBoxOff = 0x0008;
constexpr std::size_t kHidden = 0x2261;  // Bit 1 hides the boy, bit 0 hides the dog.
constexpr std::uint16_t kBoyHidden = 0x0002, kDogHidden = 0x0001;
constexpr std::size_t kBoyCol = 0x051D, kBoyRow = 0x051F, kDogCol = 0x0561, kDogRow = 0x0563;
constexpr std::uint16_t kSideCol = 3, kDogSideCol = 0x13, kCenterCol = 0x0B, kBoxRow = 0x19;
// Hit points in the figure block (+$2A), maximum in the value block (pointer at +$60, then +$0F).
constexpr std::size_t kHpField = 0x2A, kStatsField = 0x60, kStatsMaxHp = 0x0F, kWramMask = 0x1FFF;
constexpr std::size_t kChargeField = 0x2E, kBoyFullCount = 0x0B4D, kDogFullCount = 0x0B4F;
constexpr std::uint16_t kChargeFull = 0x0400, kFullCount = 15;
// Warning at low HP: passes since the last sound (low byte) and sounds so far (high byte), HP it has warned about.
constexpr std::size_t kWarnCount = 0x006E, kWarnedHp = 0x0070;
constexpr std::uint16_t kWarnMaxHp = 50, kWarnPasses = 18, kWarnSounds = 5;

std::uint16_t flags(evermore::span<const std::uint8_t> w) {
    return peek_u16(w, kHudFlags);
}

void set_flags(evermore::span<std::uint8_t> w, std::uint16_t v) {
    write_u16(w, kHudFlags, v);
}

// If a box is off ($2261 bit set), set its bit in $0B29, redraw on change and center the other figure's box.
// Otherwise clear the bit, redraw on change and move the other box back to its side ($8F898A-$8F89EB).
void layout(evermore::span<std::uint8_t> w, bool hidden, std::uint16_t off_bit, std::size_t other_col,
            std::uint16_t other_side) {
    const std::uint16_t f = flags(w);
    if (hidden) {
        set_flags(w, static_cast<std::uint16_t>(f | off_bit));
        if (f & off_bit) return;
        write_u16(w, other_col, kCenterCol);
        set_flags(w, static_cast<std::uint16_t>((f | off_bit) & ~kHudDrawn));
        return;
    }
    write_u16(w, other_col, other_side);
    set_flags(w, static_cast<std::uint16_t>(f & ~off_bit));
    if (f & off_bit) set_flags(w, static_cast<std::uint16_t>(f & ~off_bit & ~kHudDrawn));
}

Field::Hud figure_hud(evermore::span<const std::uint8_t> w, std::uint16_t holder, std::uint16_t off_bit,
                      std::size_t col, std::size_t row) {
    Field::Hud h;
    const std::uint16_t figure = peek_u16(w, holder);
    h.on = (flags(w) & kHudOn) && !(flags(w) & off_bit) && figure != 0;
    h.col = peek_u16(w, col);
    h.row = peek_u16(w, row);
    if (figure == 0) return h;
    h.hp = peek_u16(w, figure + kHpField);
    h.max_hp = peek_u16(w, (peek_u16(w, figure + kStatsField) + kStatsMaxHp) & kWramMask);
    return h;
}

}  // namespace

void init_hud_boxes(evermore::span<std::uint8_t> wram) {
    write_u16(wram, kBoyRow, kBoxRow);
    write_u16(wram, kDogRow, kBoxRow);
    write_u16(wram, kBoyCol, kSideCol);
    write_u16(wram, kDogCol, kDogSideCol);
}

HudDraw hud_pass(evermore::span<std::uint8_t> wram) {
    const std::uint16_t f = flags(wram);
    if (!(f & kHudOn)) {  // $8F8A20
        if (!(f & kHudDrawn)) return HudDraw::None;
        set_flags(wram, static_cast<std::uint16_t>(f & ~kHudDrawn));
        return HudDraw::Clear;
    }
    const std::uint16_t hidden = peek_u16(wram, kHidden);
    layout(wram, hidden & kBoyHidden, kBoyBoxOff, kDogCol, kDogSideCol);
    layout(wram, hidden & kDogHidden, kDogBoxOff, kBoyCol, kSideCol);
    const std::uint16_t now = flags(wram);
    set_flags(wram, static_cast<std::uint16_t>(now | kHudDrawn));
    return now & kHudDrawn ? HudDraw::None : HudDraw::Draw;
}

std::optional<ChargeRow> charge_row(evermore::span<std::uint8_t> wram, std::uint16_t figure) {
    const std::size_t count_at = figure == script::kBoyEntity ? kBoyFullCount : kDogFullCount;
    const std::uint16_t charge = peek_u16(wram, figure + kChargeField);
    if (charge == kChargeFull) {  // $8F8B00
        const std::uint16_t left = wrap16(peek_u16(wram, count_at) - 1);
        if (left & 0x8000) return ChargeRow{ChargeRow::Kind::Solid, 0};
        write_u16(wram, count_at, left);
        if (left == kFullCount - 1) return ChargeRow{ChargeRow::Kind::Percent, 100};
        return std::nullopt;
    }
    if (!cmp_negative(charge, kChargeFull)) {
        const auto bar = figure == script::kBoyEntity ? ChargeRow::Kind::BoyBar : ChargeRow::Kind::DogBar;
        return ChargeRow{bar, charge};
    }
    const int percent = (((charge >> 2) & 0xFF) * 100) >> 8;
    if (percent == 0) write_u16(wram, count_at, kFullCount);
    return ChargeRow{ChargeRow::Kind::Percent, percent};
}

bool low_hp_warning(evermore::span<std::uint8_t> wram) {
    const Field::Hud box = boy_hud(wram);
    if (box.hp == peek_u16(wram, kWarnedHp) || box.hp > kWarnMaxHp || box.hp > box.max_hp / 4) return false;
    const std::uint16_t count = wrap16(peek_u16(wram, kWarnCount) + 1);
    write_u16(wram, kWarnCount, count);
    if ((count & 0xFF) < kWarnPasses) return false;
    const int sounds = (count >> 8) + 1;
    const bool last = sounds == kWarnSounds;
    write_u16(wram, kWarnCount, last ? std::uint16_t{0} : wrap16(sounds << 8));
    if (last) write_u16(wram, kWarnedHp, wrap16(box.hp));
    return true;
}

Field::Hud boy_hud(evermore::span<const std::uint8_t> wram) {
    return figure_hud(wram, script::kBoy, kBoyBoxOff, kBoyCol, kBoyRow);
}

Field::Hud dog_hud(evermore::span<const std::uint8_t> wram) {
    return figure_hud(wram, script::kDog, kDogBoxOff, kDogCol, kDogRow);
}

void reset_hud(evermore::span<std::uint8_t> wram) {
    init_hud_boxes(wram);
    set_flags(wram, kHudOn);
}

void mark_hud_drawn(evermore::span<std::uint8_t> wram) {
    set_flags(wram, static_cast<std::uint16_t>(flags(wram) | kHudDrawn));
}

void forget_hud(evermore::span<std::uint8_t> wram) {
    set_flags(wram, static_cast<std::uint16_t>(flags(wram) & ~kHudDrawn));
}

Field::Hud rebuilt_hud_box(evermore::span<const std::uint8_t> wram, int box) {
    Field::Hud h = box == 0 ? boy_hud(wram) : dog_hud(wram);
    const std::uint16_t figure = peek_u16(wram, box == 0 ? script::kBoy : script::kDog);
    h.on = figure != 0 && !(flags(wram) & (box == 0 ? kBoyBoxOff : kDogBoxOff)) &&
           !(peek_u16(wram, kHidden) & (box == 0 ? kBoyHidden : kDogHidden));
    return h;
}

}  // namespace evermore

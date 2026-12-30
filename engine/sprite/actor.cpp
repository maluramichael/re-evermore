#include "sprite/actor.h"

#include <stdexcept>

#include "core/bytes.h"
#include "sprite/actor_fields.h"

namespace evermore {
namespace {

namespace f = actor_field;

// WRAM der Figurenkette und des Bezugs.
constexpr std::size_t kWramSize = 0x20000;
constexpr std::size_t kWramActorHead = 0x3DDF;  // erste Figur, weiter über +$5E
constexpr std::size_t kWramCamX = 0x59, kWramCamY = 0x5B, kWramScrollMode = 0x241F, kWramBg1X = 0x010E;
constexpr std::size_t kWramBg1Y = 0x0110, kWramPrioFlag = 0x23C1, kWramHighThreshold = 0x23C5;
constexpr std::size_t kMaxActors = 256;  // Schutz gegen eine kaputte Kette im Abzug

// Bits des Figurenblocks.
constexpr std::uint16_t kStateFront = 0x0400;  // +$10: vorn, solange $23C1 gesetzt ist
constexpr std::uint16_t kVisMask = 0x0F00, kVisHidden = 0x0800, kVisSpecial = 0x0400, kVisFront = 0x1000;
constexpr std::uint16_t kLevelBits = 0x30;
constexpr std::uint16_t kHideFeet = 0x4000, kHideBody = 0x8000;
constexpr std::uint16_t kAttrPalette = 0x000E, kAttrFlipX = 0x0040, kAttrFlipY = 0x0080;

// $8FC708 bis $CFC759: sichtbar und Priorität aus Zustand, Sichtbarkeit und Ebene der Figur.
void appearance(Actor& a, std::uint16_t state, std::uint16_t vis, std::uint16_t level_bits, std::uint16_t prio_flag) {
    if ((state & kStateFront) && prio_flag != 0) {
        a.visible = true;
        a.priority = 3;
        return;
    }
    a.visible = ((vis ^ kVisHidden) & kVisMask) != 0;
    const int want = vis & kLevelBits;
    if (level_bits == want) {
        const bool front = (vis & kVisFront) != 0;
        a.priority = front ? 3 : 2;
        a.own_priority = !front && ((vis ^ kVisSpecial) & kVisMask) == 0;
    } else {
        a.priority = level_bits < want ? 3 : 2;
    }
}

// $CFC75B: Attributwort +$0C; 0 heißt, die Stücke bringen ihre Palette mit (Maske $CE statt $CC).
void attributes(Actor& a, std::uint16_t w) {
    a.chunk_palette = w == 0;
    a.palette = static_cast<std::uint8_t>((w & kAttrPalette) >> 1);
    a.flip_x = (w & kAttrFlipX) != 0;
    a.flip_y = (w & kAttrFlipY) != 0;
    a.other_attributes = static_cast<std::uint16_t>(w & ~(kAttrPalette | kAttrFlipX | kAttrFlipY));
}

}  // namespace

Actor actor_from_bytes(evermore::span<const std::uint8_t> mem, std::size_t at, std::uint16_t prio_flag) {
    require_bytes(mem, at, f::kSize);
    const auto b = mem.subspan(at, f::kSize);
    Actor a;
    a.x = peek_u16(b, f::kX);
    a.y = peek_u16(b, f::kY);
    a.height = static_cast<std::int16_t>(peek_u16(b, f::kHeight));
    const std::uint16_t level_bits = peek_u16(b, f::kLevel) & kLevelBits;
    a.level = static_cast<std::uint8_t>(level_bits >> 4);
    a.feet = peek_u24(b, f::kFeet);
    a.body = peek_u24(b, f::kBody);
    const std::uint16_t flags = peek_u16(b, f::kFlags);
    a.hide_feet = (flags & kHideFeet) != 0;
    a.hide_body = (flags & kHideBody) != 0;
    appearance(a, peek_u16(b, f::kState), peek_u16(b, f::kVisibility), level_bits, prio_flag);
    attributes(a, peek_u16(b, f::kAttributes));
    a.draw_kind = peek_u16(b, f::kDrawKind);
    return a;
}

Actor actor_in_wram(evermore::span<const std::uint8_t> wram, std::size_t at, std::uint16_t prio_flag) {
    Actor a = actor_from_bytes(wram, at, prio_flag);
    if (a.draw_kind == kDrawSegments) a.parts = segments::segments_at(wram, peek_u16(wram, at + f::kSegments));
    return a;
}

std::vector<Actor> actors_from_wram(evermore::span<const std::uint8_t> wram) {
    require_bytes(wram, 0, kWramSize);
    const std::uint16_t prio_flag = peek_u16(wram, kWramPrioFlag);
    std::vector<Actor> out;
    for (std::size_t e = peek_u16(wram, kWramActorHead); e != 0; e = peek_u16(wram, e + f::kNext)) {
        if (out.size() == kMaxActors) throw std::runtime_error("Figurenkette $7E3DDF länger als 256 Figuren");
        out.push_back(actor_in_wram(wram, e, prio_flag));
    }
    return out;
}

bool actor_chain_valid(evermore::span<const std::uint8_t> wram) {
    if (wram.size() < kWramSize) return false;
    std::size_t n = 0;
    for (std::size_t e = peek_u16(wram, kWramActorHead); e != 0; e = peek_u16(wram, e + f::kNext)) {
        if (++n > kMaxActors || e + f::kSize > wram.size()) return false;
    }
    return true;
}

ActorView actor_view_from_wram(evermore::span<const std::uint8_t> wram) {
    require_bytes(wram, 0, kWramSize);
    ActorView v;
    v.cam_x = peek_u16(wram, kWramCamX);
    v.cam_y = peek_u16(wram, kWramCamY);
    v.scroll_mode = peek_u16(wram, kWramScrollMode);
    v.bg1_x = peek_u16(wram, kWramBg1X);
    v.bg1_y = peek_u16(wram, kWramBg1Y);
    v.high_threshold = peek_u16(wram, kWramHighThreshold);
    return v;
}

}  // namespace evermore

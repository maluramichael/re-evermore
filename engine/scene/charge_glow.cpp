#include "scene/charge_glow.h"

#include "core/bytes.h"
#include "script/memory.h"
#include "sprite/actor_word.h"

namespace evermore {
namespace {

constexpr std::size_t kPaletteHold = 0x22EB, kControlled = 0x0F44, kPass = 0x0B19;
constexpr std::size_t kFullTimer = 0x0B47, kChanged = 0x0B49, kAlways = 0x0B4B;
constexpr std::size_t kBoyPalette = 0x0A2F, kDogPalette = 0x0A79, kFigureField9A = 0x9A;
constexpr std::uint16_t kFull = 0x0400, kFlashFrame = 15;
constexpr int kBoyFirstColor = 225, kDogFirstColor = 241, kColors = 15;
constexpr std::uint32_t kPaletteBank = 0x900000;
// Ziele der Mischung: heller Blitz ($8F:96F6) und das Abdunkeln, das das Original aus den Bytes ab $80:8000 nimmt.
constexpr std::uint32_t kFlashColors = 0x8F96F6, kDarkColors = 0x808000;
constexpr std::uint16_t kFlashAmount = 0x30, kDarkAmount = 0x40;

// $90D392: je Anteil (from * (256 - amount) + to * amount) / 256.
std::uint16_t blend(std::uint16_t from, std::uint16_t to, std::uint16_t amount) {
    std::uint16_t out = 0;
    for (const int shift : {0, 5, 10}) {
        const unsigned f = (from >> shift) & 0x1F, t = (to >> shift) & 0x1F;
        out = static_cast<std::uint16_t>(out | (((f * (256u - amount) + t * amount) >> 8) & 0x1F) << shift);
    }
    return out;
}

struct Figure {
    std::uint16_t address, palette_at;
    int first_color;
};

ObjColorUpload tinted(evermore::span<std::uint8_t> wram, const SpriteRom& rom, const Figure& f, std::uint32_t target,
                      std::uint16_t amount) {
    const std::uint32_t source = kPaletteBank + peek_u16(wram, f.palette_at) + 2u;
    ObjColorUpload u{f.first_color, {}};
    for (unsigned i = 0; i < kColors; ++i)
        u.colors.push_back(blend(rom.word(source + 2 * i), rom.word(target + 2 * i), amount));
    write_u16(wram, kChanged, wrap16(peek_u16(wram, kChanged) + 1));
    return u;
}

// $8F9597: die Farben aus dem Palettenpuffer zurück.
ObjColorUpload restored(evermore::span<std::uint8_t> wram, const Figure& f) {
    write_u16(wram, kChanged, 0);
    ObjColorUpload u{f.first_color, {}};
    for (int i = 0; i < kColors; ++i)
        u.colors.push_back(peek_u16(wram, script::kPaletteBuffer + 2u * static_cast<unsigned>(f.first_color + i)));
    return u;
}

}  // namespace

ChargeGlow charge_glow(evermore::span<std::uint8_t> wram, const SpriteRom& rom) {
    ChargeGlow out;
    if (wram[kPaletteHold] & 1) return out;
    const Figure f = peek_u16(wram, kControlled) == script::kBoyEntity
                         ? Figure{script::kBoyEntity, kBoyPalette, kBoyFirstColor}
                         : Figure{script::kDogEntity, kDogPalette, kDogFirstColor};
    if (peek_u16(wram, kAlways) == 0 && peek_u16(wram, f.address + kFigureField9A) != 0) return out;
    if (const std::uint16_t timer = peek_u16(wram, kFullTimer)) {
        write_u16(wram, kFullTimer, wrap16(timer - 1));
        if (timer == 1) {
            out.full_sound = true;
            out.colors = restored(wram, f);
        } else if (timer == kFlashFrame) {
            out.colors = tinted(wram, rom, f, kFlashColors, kFlashAmount);
        }
        return out;
    }
    const std::uint16_t charge = peek_u16(wram, f.address + static_cast<std::size_t>(ActorWord::Charge));
    if (charge == 0 || !cmp_negative(charge, kFull)) {
        if (peek_u16(wram, kChanged) != 0) out.colors = restored(wram, f);
        return out;
    }
    const std::uint16_t pass = peek_u16(wram, kPass);
    if ((pass & 0x0F) == 0)
        out.colors = restored(wram, f);
    else if ((pass & 0x07) == 0)
        out.colors = tinted(wram, rom, f, kDarkColors, kDarkAmount);
    return out;
}

}  // namespace evermore

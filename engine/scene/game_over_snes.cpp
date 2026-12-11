#include "scene/game_over_snes.h"

#include <cstddef>
#include <vector>

#include "script/memory.h"

namespace evermore {
namespace {

constexpr std::size_t kFirstFaded = 16, kFirstObj = 128, kFirstParty = 224;  // CGRAM-Farben

// OBJ-Farben ab first: in den Palettenpuffer und in die CGRAM-Warteschlange.
void put_obj(std::size_t first, std::vector<std::uint16_t> colors, ActorEngine& actors,
             evermore::span<std::uint8_t> wram) {
    for (std::size_t i = 0; i < colors.size(); ++i)
        write_u16(wram, script::kPaletteBuffer + 2 * (first + i), colors[i]);
    actors.queue_colors({static_cast<int>(first), std::move(colors)});
}

}  // namespace

std::uint16_t dim_color(std::uint16_t color, int light) {
    int out = 0;
    for (int shift = 0; shift < 15; shift += 5) out |= ((((color >> shift) & 0x1F) * light) >> 8) << shift;
    return static_cast<std::uint16_t>(out);
}

GameOverSnes::GameOverSnes(const Field& field, Bytes wram, const HudAssets& hud) : hud_(hud.colors) {
    for (std::size_t i = kFirstFaded; i < kFirstObj; ++i) saved_[i] = field.palette[i];
    for (std::size_t i = kFirstObj; i < saved_.size(); ++i) saved_[i] = peek_u16(wram, script::kPaletteBuffer + 2 * i);
}

void GameOverSnes::scene(int light, Field& field, ActorEngine& actors, evermore::span<std::uint8_t> wram) const {
    for (std::size_t i = kFirstFaded; i < kFirstObj; ++i)
        field.palette[i] = field.colors[i] = dim_color(saved_[i], light);
    std::vector<std::uint16_t> obj;
    for (std::size_t i = kFirstObj; i < kFirstParty; ++i) obj.push_back(dim_color(saved_[i], light));
    put_obj(kFirstObj, std::move(obj), actors, wram);
}

void GameOverSnes::party(int light, ActorEngine& actors, evermore::span<std::uint8_t> wram,
                         std::array<std::uint16_t, 8>& hud_out) const {
    std::vector<std::uint16_t> obj(kFirstParty - kFirstObj, 0);
    for (std::size_t i = kFirstParty; i < saved_.size(); ++i) obj.push_back(dim_color(saved_[i], light));
    put_obj(kFirstObj, std::move(obj), actors, wram);
    for (std::size_t i = 0; i < hud_out.size(); ++i) hud_out[i] = dim_color(hud_[i], light);
}

}  // namespace evermore

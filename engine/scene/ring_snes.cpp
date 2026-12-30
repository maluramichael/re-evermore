#include "scene/ring_snes.h"

#include <algorithm>

#include "script/memory.h"
#include "text/window_snes.h"

namespace evermore {
namespace {

constexpr std::uint16_t kGrayPalette = 0xA8F0;  // $90:A8F0
constexpr int kGrayRow = 4;
constexpr std::size_t kDimFirst = 0x11, kDimEnd = 0x80, kMapFirst = 0x10;
constexpr std::uint16_t kHalfColor = 0x3DEF;         // je Kanal ohne das oberste Bit nach dem Halbieren
constexpr std::uint16_t kPriceBackPalette = 0xAAF0;  // $8E9FE7
// The nine window patterns as sprites, from the animation script $CA5D6E.
constexpr std::uint32_t kPriceBackSprites = 0xD1468B, kPriceBackBytes = 7, kPriceBacks = 9;
constexpr std::uint32_t kCursorSprite = 0xCD32C9;
constexpr std::uint8_t kCursorAttr = 0x3C, kIconAttr = 0x30;
constexpr std::uint32_t kMarkerSprites = 0xC500DB, kMarkerAttrs = 0x8EB506, kCollarMarkers = 0x8EB512;
constexpr std::size_t kCollarStyle = 0x2363;
// $90CC8C: Farbe $BE (OBJ-Zeile 3, Farbe 14) kommt aus $0F52.
constexpr std::size_t kChargeColor = 0x0F52, kChargeColorIndex = 0xBE;

SpriteDraw draw_at(menu::RingPoint screen, std::uint8_t attr, std::uint32_t metasprite) {
    SpriteDraw d;
    d.x = screen.x;
    d.y = screen.y;
    d.attr = attr;
    d.metasprite = metasprite;
    return d;
}

}  // namespace

void RingSnes::darken(const FieldRing& ring, const Field& field, MapSnes& out) {
    obj_before_ = out.obj_colors();
    if (!ring.menu().shop()) out.load_obj_palette(kGrayRow, kGrayPalette);
    std::array<std::uint16_t, kDimEnd - kDimFirst> dim{};
    for (std::size_t i = 0; i < dim.size(); ++i)
        dim[i] = static_cast<std::uint16_t>((field.palette[kDimFirst + i] >> 1) & kHalfColor);
    out.map().queue_colors(static_cast<int>(kDimFirst), dim);
}

// $90CF10: the row of a palette as attribute bits, loaded into a free one if it is new. Sind alle drei Plätze belegt,
// ist es Zeile 0 ($90CF58).
std::uint8_t RingSnes::place_palette(std::uint16_t palette, MapSnes& out) {
    auto slot = std::find(slots_.begin(), slots_.end(), palette);
    if (slot == slots_.end()) {
        slot = std::find(slots_.begin(), slots_.end(), std::uint16_t{0});
        if (slot == slots_.end()) return 0;
        *slot = palette;
        out.load_obj_palette(static_cast<int>(slot - slots_.begin()), palette);
    }
    return static_cast<std::uint8_t>(2 * (slot - slots_.begin()));
}

void RingSnes::load_palettes(const FieldRing& ring, MapSnes& out) {
    slots_.fill(0);
    if (ring.menu().shop()) {
        coin_attribute_ = place_palette(kCoinPalette, out);
        price_back_attribute_ = place_palette(kPriceBackPalette, out);
    }
    const menu::RingList& list = ring.menu().list();
    for (int i = 0; i < list.count; ++i) {
        const auto n = static_cast<std::size_t>(i);
        icon_attributes_[n] = place_palette(ring.tables().entry(list.ids[n]).palette, out);
    }
}

// The coin beside the price and beside the purse, then the piece of the window pattern behind the first ($8EAE85).
std::vector<SpriteDraw> RingSnes::coin_draws(Bytes wram) const {
    const auto coin_attr = static_cast<std::uint8_t>(kIconAttr | coin_attribute_);
    const std::uint32_t coin = FieldActors::coin_sprite(wram);
    const std::uint16_t pattern = peek_u16(wram, script::kWindowPatternOption);
    const std::uint32_t piece = pattern >= kWindowPattern0 ? (pattern - kWindowPattern0) / 16u : 0u;
    std::vector<SpriteDraw> out;
    if (coin != 0) {
        out.push_back(draw_at({0xE8, 0x14}, coin_attr, coin));
        out.push_back(draw_at({kPurseCoinX, kPurseCoinY}, coin_attr, coin));
    }
    out.push_back(draw_at({0xE0, 0x10}, static_cast<std::uint8_t>(kIconAttr | price_back_attribute_),
                          kPriceBackSprites + kPriceBackBytes * std::min(piece, kPriceBacks - 1)));
    return out;
}

std::vector<SpriteDraw> RingSnes::draws(const FieldRing& ring, Bytes wram, bool cursor,
                                        std::uint16_t frame_counter) const {
    const menu::Ring& menu = ring.menu();
    const menu::RingPoint camera{FieldActors::camera_x(wram), FieldActors::camera_y(wram)};
    const menu::RingInventory inventory = menu::read_ring_inventory(ring.tables(), wram);
    // $8E9C5B: the icons of ingredients are drawn five pixels up and to the left, the cursor is not.
    const int shift = menu.kind() == menu::RingKind::BuyIngredients ? -5 : 0;
    std::vector<SpriteDraw> out;
    if (menu.shop() && menu.titled()) out = coin_draws(wram);
    if (cursor)
        out.push_back(draw_at(menu::ring_screen_point(menu.cursor_point(), camera), kCursorAttr, kCursorSprite));
    for (int i = 0; i < menu.list().count; ++i) {
        const auto n = static_cast<std::size_t>(i);
        const menu::RingPoint place = menu::ring_screen_point(menu.icon_point(i), camera);
        const menu::RingPoint at{wrap16(place.x + shift), wrap16(place.y + shift)};
        const std::uint16_t parameter = ring.tables().entry(menu.list().ids[n]).parameter;
        const menu::RingMark mark = menu::ring_mark(ring.tables(), inventory, menu.flags(), parameter);
        if (mark != menu::RingMark::None) {
            // Versatz in den Markierungstabellen, beim Halsband nach seiner Art ($2363).
            std::size_t marker = 0;
            if (mark == menu::RingMark::Collar)
                marker = peek_u16(rom_, hirom_to_file(kCollarMarkers) + peek_u16(wram, kCollarStyle));
            const auto attr =
                static_cast<std::uint8_t>(peek_u16(rom_, hirom_to_file(kMarkerAttrs) + marker) | kIconAttr);
            out.push_back(draw_at(at, attr, peek_u24(rom_, hirom_to_file(kMarkerSprites) + marker)));
        }
        if (menu.marked() == i && !menu::ring_blink_visible(frame_counter)) continue;
        if (const std::uint32_t body = ring.icon(i).body())
            out.push_back(draw_at(at, static_cast<std::uint8_t>(kIconAttr | icon_attributes_[n]), body));
    }
    return out;
}

void RingSnes::restore(const Field& field, Bytes wram, MapSnes& out) const {
    out.map().queue_colors(static_cast<int>(kMapFirst),
                           evermore::span(field.palette).subspan(kMapFirst, kDimEnd - kMapFirst));
    ObjColorUpload obj{ObjPaletteSnes::kFirstColor, {obj_before_.begin(), obj_before_.end()}};
    obj.colors[kChargeColorIndex - ObjPaletteSnes::kFirstColor] = peek_u16(wram, kChargeColor);
    out.queue_colors({obj});
}

}  // namespace evermore

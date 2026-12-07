#include "scene/ring_snes.h"

#include <algorithm>

namespace evermore {
namespace {

constexpr std::uint16_t kGrayPalette = 0xA8F0;  // $90:A8F0
constexpr int kGrayRow = 4;
constexpr std::size_t kDimFirst = 0x11, kDimEnd = 0x80, kMapFirst = 0x10;
constexpr std::uint16_t kHalfColor = 0x3DEF;  // je Kanal ohne das oberste Bit nach dem Halbieren
constexpr std::uint32_t kCursorSprite = 0xCD32C9;
constexpr std::uint8_t kCursorAttr = 0x3C, kIconAttr = 0x30;
constexpr std::uint32_t kMarkerSprites = 0xC500DB, kMarkerAttrs = 0x8EB506, kCollarMarkers = 0x8EB512;
constexpr std::size_t kEquippedWeapon = 0x0ABA, kCollarStyle = 0x2363;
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

void RingSnes::darken(const Field& field, MapSnes& out) {
    obj_before_ = out.obj_colors();
    out.load_obj_palette(kGrayRow, kGrayPalette);
    std::array<std::uint16_t, kDimEnd - kDimFirst> dim{};
    for (std::size_t i = 0; i < dim.size(); ++i)
        dim[i] = static_cast<std::uint16_t>((field.palette[kDimFirst + i] >> 1) & kHalfColor);
    out.map().queue_colors(static_cast<int>(kDimFirst), dim);
}

void RingSnes::load_palettes(const FieldRing& ring, MapSnes& out) {
    slots_.fill(0);
    const menu::RingList& list = ring.menu().list();
    for (int i = 0; i < list.count; ++i) {
        const auto n = static_cast<std::size_t>(i);
        const std::uint16_t palette = ring.tables().entry(list.ids[n]).palette;
        auto slot = std::find(slots_.begin(), slots_.end(), palette);
        if (slot == slots_.end()) {
            slot = std::find(slots_.begin(), slots_.end(), std::uint16_t{0});
            if (slot != slots_.end()) {
                *slot = palette;
                out.load_obj_palette(static_cast<int>(slot - slots_.begin()), palette);
            }
        }
        // Sind alle drei Plätze belegt, bekommt das Symbol Zeile 0 ($90CF58).
        icon_attributes_[n] =
            slot == slots_.end() ? std::uint8_t{0} : static_cast<std::uint8_t>(2 * (slot - slots_.begin()));
    }
}

// $8EB44D-$8EB4C9: angelegte Waffe oder angelegtes Ausrüstungsstück; marker ist der Versatz in den Markierungstabellen.
bool RingSnes::equipped(const FieldRing& ring, Bytes wram, std::uint16_t parameter, std::size_t& marker) const {
    marker = 0;
    const std::uint16_t flags = ring.menu().flags();
    if (flags & menu::kRingMarksWeapon) return peek_u16(wram, kEquippedWeapon) == parameter;
    if (!(flags & menu::kRingMarksGear)) return false;
    const std::uint16_t record = ring.tables().gear_record(parameter);
    for (const menu::GearSlot slot : {menu::GearSlot::Armor, menu::GearSlot::Gloves, menu::GearSlot::Helmet})
        if (peek_u16(wram, menu::kGearAddress[static_cast<std::size_t>(slot)]) == record) return true;
    if (peek_u16(wram, menu::kGearAddress[static_cast<std::size_t>(menu::GearSlot::Collar)]) != record) return false;
    marker = peek_u16(rom_, hirom_to_file(kCollarMarkers) + peek_u16(wram, kCollarStyle));
    return true;
}

std::vector<SpriteDraw> RingSnes::draws(const FieldRing& ring, Bytes wram, bool cursor,
                                        std::uint16_t frame_counter) const {
    const menu::Ring& menu = ring.menu();
    const menu::RingPoint camera{FieldActors::camera_x(wram), FieldActors::camera_y(wram)};
    std::vector<SpriteDraw> out;
    if (cursor)
        out.push_back(draw_at(menu::ring_screen_point(menu.cursor_point(), camera), kCursorAttr, kCursorSprite));
    for (int i = 0; i < menu.list().count; ++i) {
        const auto n = static_cast<std::size_t>(i);
        const menu::RingPoint at = menu::ring_screen_point(menu.icon_point(i), camera);
        std::size_t marker = 0;
        if (equipped(ring, wram, ring.tables().entry(menu.list().ids[n]).parameter, marker)) {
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
                           std::span(field.palette).subspan(kMapFirst, kDimEnd - kMapFirst));
    ObjColorUpload obj{ObjPaletteSnes::kFirstColor, {obj_before_.begin(), obj_before_.end()}};
    obj.colors[kChargeColorIndex - ObjPaletteSnes::kFirstColor] = peek_u16(wram, kChargeColor);
    out.queue_colors({obj});
}

}  // namespace evermore

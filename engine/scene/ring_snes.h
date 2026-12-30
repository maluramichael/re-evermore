#pragma once
// SNES-Ausgabe des Ringmenüs (Zustand: scene/field_ring): abgedunkelte Karte und graue Gegner in der CGRAM, die
// Paletten der Symbole in den OBJ-Zeilen 0 bis 2, Cursor, Markierung und Symbole als Zeichenaufträge vor HUD-Figur und
// Figuren, und beim Schließen die Farben zurück. Eine Ausgabe ohne SNES-Grenzen zeichnet den Ring aus FieldRing selbst.
#include <array>
#include <cstdint>
#include <vector>

#include "core/bytes.h"
#include "scene/field.h"
#include "scene/field_ring.h"
#include "scene/map_snes.h"
#include "sprite/sprite_snes.h"

namespace evermore {

class RingSnes {
public:
    // rom muss länger leben als die Ausgabe.
    explicit RingSnes(Bytes rom) : rom_(rom) {}

    // Beim Öffnen: graue Palette in OBJ-Zeile 4 ($90CCD8, not for a shop), Kartenfarben halbiert ($90D013).
    void darken(const FieldRing& ring, const Field& field, MapSnes& out);
    // Beim Laden der Symbole: ihre Paletten, höchstens drei verschiedene ($90CF10).
    void load_palettes(const FieldRing& ring, MapSnes& out);
    // Eine Zeichnung des Rings ($8EB520, $8EB33D): Cursor, dann je Eintrag Markierung und Symbol. frame_counter:
    // Bildzähler $0100 für das blinkende Symbol.
    std::vector<SpriteDraw> draws(const FieldRing& ring, Bytes wram, bool cursor, std::uint16_t frame_counter) const;
    // Beim Schließen: Kartenfarben und OBJ-Farben zurück ($90D043, $90CC8C).
    void restore(const Field& field, Bytes wram, MapSnes& out) const;

private:
    std::uint8_t place_palette(std::uint16_t palette, MapSnes& out);
    std::vector<SpriteDraw> coin_draws(Bytes wram) const;

    Bytes rom_;
    // OBJ-Farben vor dem Ring. Das Original lädt sie aus seinem Palettenpuffer ($7E6289) zurück; die Engine führt
    // dort nicht alle Zeilen, im CGRAM stehen sie aber.
    std::array<std::uint16_t, 128> obj_before_{};
    std::array<std::uint16_t, 3> slots_{};                              // belegte Symbolpaletten ($128A)
    std::uint8_t coin_attribute_ = 0, price_back_attribute_ = 0;        // of a shop ring ($0DF9, $0DE9)
    std::array<std::uint8_t, menu::RingList::kMax> icon_attributes_{};  // Palettenbits je Symbol (+$0C)
};

}  // namespace evermore

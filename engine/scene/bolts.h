#pragma once
// Blitze (Titelszene, Vorspann im Labor auf Karte 70): Skriptbefehl $B5 ($8CEC1C) legt über $90DCE3 einen Effekt vom
// Typ $1A an (Satz $90:DB19, Verteiler $90DD49), acht Plätze zu $2C Byte ab $7E6387, vergeben im Ring ($0EC4). Jeder
// Durchlauf ($90DE81 am Ende des Figurendurchlaufs $8FAF5F) zählt die Lebensdauer herunter und zeichnet einen lebenden
// Blitz als Zickzack vom Start zum Ziel ($90DFCC -> $91CA79): je Glied ein Zufallszug, die Richtung wird um bis zu 32
// Stufen verstellt und auf Achtelschritte gerundet, das Glied kommt aus der Tabelle $C9:060A (Metasprite, Versatz).
//
// Zustand mit Bedeutung: Start, Ziel, Lebensdauer und Palettenzeile je Blitz. Die Glieder entstehen als
// Zeichenaufträge (SpriteDraw) für die SNES-Ausgabe; der Zufall ist Spielzustand im Speicher der VM ($0133-$0139).
#include <array>
#include <cstdint>
#include <vector>

#include "script/vm.h"
#include "sprite/sprite_rom.h"
#include "sprite/sprite_snes.h"

namespace evermore {

struct Bolt {
    bool active = false;
    std::uint16_t owner = 0;                   // Figur, für die der Blitz läuft (+$10)
    std::uint16_t x = 0, y = 0;                // Start in Kartenpixeln (+$14, +$16)
    std::uint16_t target_x = 0, target_y = 0;  // Ziel (+$20, +$22)
    std::int16_t life = 0;                     // Durchläufe (+$24); wird vor dem Zeichnen heruntergezählt
    std::uint8_t palette = 0;                  // OBJ-Palette (+$0C = palette * 2)
};

class Bolts {
public:
    static constexpr int kSlots = 8;
    // $90DC44: alle Plätze frei, Ring auf den ersten.
    void clear();
    // $90DC58: nächster Platz im Ring, auch wenn er belegt ist.
    void spawn(const Bolt& b);
    // $90DE81/$90DFCC: Lebensdauer herunter, frei bei unter 0, sonst Glieder als Zeichenaufträge an out.
    void tick(const SpriteRom& rom, script::Vm& vm, std::uint16_t cam_x, std::uint16_t cam_y,
              std::vector<SpriteDraw>& out);
    const std::array<Bolt, kSlots>& slots() const { return slots_; }
    // Palettenzeilen, die Blitze gerade benutzen (für die Vergabe der OBJ-Paletten, $90CE43).
    unsigned palette_rows_in_use() const;

private:
    std::array<Bolt, kSlots> slots_{};
    int next_ = 0;
};

// $80AEAB: Richtung von (0, 0) nach (dx, dy) in 256 Stufen (0 rechts, $40 unten), über die Divisionseinheit und die
// Tabelle $80:8B25; adx und ady sind die Beträge ($12, $14).
std::uint16_t bolt_direction(const SpriteRom& rom, std::int16_t dx, std::int16_t dy, std::uint16_t& adx,
                             std::uint16_t& ady);

}  // namespace evermore
